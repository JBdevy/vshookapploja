package com.hookdeveloper.catlive.remote;

import android.content.*;
import android.net.*;
import android.net.nsd.*;
import android.net.wifi.WifiManager;
import android.os.*;
import android.graphics.*;
import android.util.LruCache;
import org.json.*;
import java.io.*;
import java.net.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicReference;

final class RemoteSession {
    interface Listener { void onChanged(); default void onWaveformsChanged(){} default void onLocalChanged(){onChanged();} default void onLocalCommand(JSONObject command){} void onMessage(String message); }
    static final class Peer { final String name,host; final int port; Peer(String name,String host,int port){this.name=name;this.host=host;this.port=port;} }
    final Handler main=new Handler(Looper.getMainLooper());
    final List<Peer> peers=new ArrayList<>();
    final LruCache<String,Bitmap> images=new LruCache<String,Bitmap>(24*1024*1024){protected int sizeOf(String key,Bitmap b){return b.getAllocationByteCount();}};
    final Set<String> requestedImages=new HashSet<>();
    private final NsdManager nsd;
    private final WifiManager.MulticastLock multicast;
    private final ExecutorService reader=Executors.newSingleThreadExecutor();
    private final ThreadPoolExecutor writer=new ThreadPoolExecutor(1,1,0,TimeUnit.SECONDS,new ArrayBlockingQueue<>(128));
    private final ConnectivityManager connectivity;
    private final ConnectivityManager.NetworkCallback networkCallback;
    private final AtomicReference<JSONObject> nextState=new AtomicReference<>();
    private NsdManager.DiscoveryListener discovery;
    private final ArrayDeque<NsdServiceInfo> resolves=new ArrayDeque<>();
    private boolean resolving=false,active=false,closed=false,connecting=false;
    private volatile int generation=0;
    private int discoveryGeneration=0;
    volatile JSONObject state;
    JSONObject confirmedState;final RemoteFeedback feedback=new RemoteFeedback();
    final RemoteBlockFeedback blockFeedback=new RemoteBlockFeedback();
    private Runnable blockTimer;
    private void cancelBlockFeedback(){if(blockTimer!=null)main.removeCallbacks(blockTimer);blockTimer=null;blockFeedback.clear();}
    private JSONObject receiveBlockFeedback(JSONObject value){
        if(blockTimer!=null)main.removeCallbacks(blockTimer);blockTimer=null;
        long now=SystemClock.elapsedRealtime();JSONObject shown=blockFeedback.receive(value,now);
        scheduleBlockFeedback(now);
        return shown;
    }
    private void scheduleBlockFeedback(long now){
        if(blockTimer!=null)main.removeCallbacks(blockTimer);blockTimer=null;
        if(blockFeedback.deadline>=0){
            blockTimer=()->{blockTimer=null;if(!connected||!active||closed)return;JSONObject prepared=blockFeedback.advance(SystemClock.elapsedRealtime());if(prepared!=null){state=feedback.overlay(prepared);if(listener!=null)listener.onLocalChanged();}};
            main.postDelayed(blockTimer,Math.max(1,blockFeedback.deadline-now));
        }
    }
    final RemoteProjectOpening projectOpening=new RemoteProjectOpening();
    volatile String mode="";
    String status="",peerName="",lastError="";
    boolean connected=false,requiresPin=false,noticesPin=false;
    private Peer selected;
    private String resumeMode="",resumePin="";
    private volatile Socket socket;
    private volatile RemoteCipher cipher;
    private long sequence=0;
    private int subscription=0;
    private final SharedPreferences settings;
    private final RemoteMainAudioPlayer mainAudio = new RemoteMainAudioPlayer();
    private boolean receivesMainAudio;
    private Boolean mainAudioSubscription;
    private boolean mainAudioAvailable;
    Listener listener;
    private final Map<String,Long> noticeRequests=new HashMap<>();
    RemoteSession(Context context){
        settings=context.getSharedPreferences("catlive.remote", Context.MODE_PRIVATE);
        receivesMainAudio=settings.getBoolean("receiveMainAudio", true);
        nsd=(NsdManager)context.getSystemService(Context.NSD_SERVICE);
        connectivity=(ConnectivityManager)context.getSystemService(Context.CONNECTIVITY_SERVICE);
        WifiManager wifi=(WifiManager)context.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        multicast=wifi.createMulticastLock("CatLive Remote discovery");multicast.setReferenceCounted(false);
        networkCallback=new ConnectivityManager.NetworkCallback(){public void onAvailable(Network n){main.post(()->{if(active&&!connected)browse();});}};
        connectivity.registerDefaultNetworkCallback(networkCallback);
    }
    void changed(){if(listener!=null)listener.onChanged();}
    void message(String text){main.post(()->{if(listener!=null)listener.onMessage(text);});}
    void resume(){if(closed||(active&&(connected||connecting)))return;active=true;if(selected!=null)connect(selected);else browse();}
    void suspend(){resetWaveforms("");cancelBlockFeedback();feedback.clear();if(confirmedState!=null)state=confirmedState;active=false;generation++;disconnectSocket();connected=false;connecting=false;stopDiscovery();changed();}
    void close(){closed=true;suspend();mainAudio.close();connectivity.unregisterNetworkCallback(networkCallback);reader.shutdownNow();writer.shutdownNow();images.evictAll();}
    void exit(){resetWaveforms("");cancelBlockFeedback();projectOpening.clear();feedback.clear();confirmedState=null;selected=null;resumeMode="";resumePin="";mode="";state=null;sequence=0;subscription=0;noticeRequests.clear();generation++;disconnectSocket();connected=false;connecting=false;status="";browse();changed();}
    void browse(){
        if(!active||closed)return;stopDiscovery();peers.clear();status="Procurando PCs…";changed();
        final int token=++discoveryGeneration;
        try{multicast.acquire();}catch(RuntimeException ignored){}
        discovery=new NsdManager.DiscoveryListener(){
            public void onDiscoveryStarted(String t){}
            public void onDiscoveryStopped(String t){}
            public void onStartDiscoveryFailed(String t,int error){main.post(()->{if(token==discoveryGeneration){status="Falha ao buscar na rede. Verifique o Wi-Fi e tente novamente.";changed();}});}
            public void onStopDiscoveryFailed(String t,int error){}
            public void onServiceFound(NsdServiceInfo service){main.post(()->{if(token!=discoveryGeneration)return;resolves.add(service);resolveNext(token);});}
            public void onServiceLost(NsdServiceInfo service){main.post(()->{if(token!=discoveryGeneration)return;peers.removeIf(p->p.name.equals(service.getServiceName()));changed();});}
        };
        try{nsd.discoverServices("_jaras-live._tcp.",NsdManager.PROTOCOL_DNS_SD,discovery);}catch(RuntimeException e){status="Não foi possível buscar dispositivos nesta rede.";changed();}
        main.postDelayed(()->{if(token==discoveryGeneration&&active&&!connected&&!connecting)browse();},20000);
    }
    private void resolveNext(int token){
        if(resolving||resolves.isEmpty()||token!=discoveryGeneration)return;
        resolving=true;NsdServiceInfo service=resolves.removeFirst();
        nsd.resolveService(service,new NsdManager.ResolveListener(){
            public void onResolveFailed(NsdServiceInfo s,int error){main.post(()->{if(token!=discoveryGeneration)return;resolving=false;resolveNext(token);});}
            public void onServiceResolved(NsdServiceInfo s){main.post(()->{
                if(token!=discoveryGeneration)return;resolving=false;
                java.net.InetAddress host=preferredAddress(s);
                if(host!=null)resolvedPeer(new Peer(s.getServiceName(),host.getHostAddress(),s.getPort()));
                resolveNext(token);
            });}
        });
    }
    // A Windows PC answers with its IPv4 and its local IPv6 (fe80::). A connection to
    // the local IPv6 can hang; the IPv4 always works on the same Wi-Fi.
    private static java.net.InetAddress preferredAddress(NsdServiceInfo service){
        if(android.os.Build.VERSION.SDK_INT>=34){
            java.util.List<java.net.InetAddress> addresses=service.getHostAddresses();
            for(java.net.InetAddress address:addresses)if(address instanceof java.net.Inet4Address)return address;
            for(java.net.InetAddress address:addresses)if(!address.isLinkLocalAddress())return address;
            if(!addresses.isEmpty())return addresses.get(0);
        }
        return service.getHost();
    }
    void resolvedPeer(Peer peer){
        peers.removeIf(p->p.name.equals(peer.name));peers.add(peer);
        if(!connected&&!connecting)status="Escolha o computador";
        if(active&&!closed&&!connected&&selected!=null&&selected.name.equals(peer.name)){
            // A restarted host publishes a new port. Cancel only the stale
            // pending attempt to that same service; keep live sessions intact.
            if(connecting&&(selected.port!=peer.port||!selected.host.equals(peer.host))){generation++;disconnectSocket();connecting=false;}
            if(!connecting)connect(peer);
        }
        changed();
    }
    private void stopDiscovery(){discoveryGeneration++;if(discovery!=null){try{nsd.stopServiceDiscovery(discovery);}catch(RuntimeException ignored){}discovery=null;}resolves.clear();resolving=false;if(multicast.isHeld())multicast.release();}
    void connect(Peer peer){
        if(!active||closed||connecting)return;
        selected=peer;peerName=peer.name;generation++;int token=generation;
        disconnectSocket();connecting=true;connected=false;mode="";sequence=0;status="Conectando…";lastError="";changed();
        reader.execute(()->run(peer,token));
    }
    private int presentationAttempt;
    private void waitForPresentation(int token) {
        final int ticket = ++presentationAttempt;
        main.postDelayed(() -> {
            if (ticket == presentationAttempt && token == generation && active && connected)
                disconnectSocket();
        }, 10000);
    }
    private void run(Peer peer,int token){
        Socket connection=new Socket();
        try{
            synchronized(this){if(token!=generation)return;socket=connection;}
            connection.setTcpNoDelay(true);connection.setKeepAlive(true);connection.connect(new InetSocketAddress(peer.host,peer.port),8000);connection.setSoTimeout(15000);
            RemoteCipher keys=new RemoteCipher(Build.MODEL);cipher=keys;
            OutputStream out=connection.getOutputStream();InputStream in=connection.getInputStream();
            RemoteWire.writeFrame(out,keys.hello());String name=keys.accept(RemoteWire.readFrame(in));
            RemoteWire.writeFrame(out,keys.seal(new byte[]{0}));RemoteCipher.check(Arrays.equals(keys.open(RemoteWire.readFrame(in)),new byte[]{0}));
            connection.setSoTimeout(0);
            main.post(()->{if(token!=generation)return;connected=true;connecting=false;waitForPresentation(token);peerName=name;status="Conectado";stopDiscovery();changed();});
            while(!connection.isClosed()&&token==generation){byte[] payload=keys.open(RemoteWire.readFrame(in));RemoteCipher.check(payload.length>5&&payload[0]==1&&payload[1]==0x4a&&payload[2]==0x4c&&payload[3]==2);int kind=payload[4]&255;
                if(kind==12){decodeWaveformPage(payload,token);continue;}
                if(kind==10){if(token==generation)mainAudio.enqueue(payload);continue;}
                if(kind==4){RemoteCipher.check(payload.length>=37);java.nio.ByteBuffer b=java.nio.ByteBuffer.wrap(payload,5,32);String project=new UUID(b.getLong(),b.getLong()).toString(),id=new UUID(b.getLong(),b.getLong()).toString();byte[] bytes=Arrays.copyOfRange(payload,37,payload.length);RemoteCipher.check(bytes.length<=1572864);BitmapFactory.Options options=new BitmapFactory.Options();options.inJustDecodeBounds=true;BitmapFactory.decodeByteArray(bytes,0,bytes.length,options);if(options.outWidth>0&&options.outHeight>0){options.inJustDecodeBounds=false;options.inSampleSize=1;while(Math.max(options.outWidth,options.outHeight)/options.inSampleSize>2048)options.inSampleSize*=2;Bitmap bitmap=BitmapFactory.decodeByteArray(bytes,0,bytes.length,options);main.post(()->{if(token==generation&&RemoteModel.same(project,RemoteModel.id(state,"project"))&&bitmap!=null){images.put(id.toLowerCase(Locale.ROOT),bitmap);changed();}});}continue;}
                String json=new String(payload,5,payload.length-5,java.nio.charset.StandardCharsets.UTF_8);
                if(kind==2){JSONObject value=new JSONObject(json);long seq=value.getLong("sequence");if(seq>sequence){sequence=seq;nextState.set(value);main.post(()->publishNext(token));}sendPacket(3,seq,token);}
                else if(kind==6){JSONObject value=new JSONObject(json);main.post(()->accessStatus(value,token));}
                else if(kind==7){JSONObject value=new JSONObject(json);main.post(()->{if(token==generation&&noticeRequests.remove(value.optString("commandID"))!=null)message(value.optBoolean("accepted")?"Recado enviado":"O computador recusou o recado");});}
            }
        }catch(Exception e){if(token==generation)main.post(()->{lastError=e.getMessage()==null?"Conexão interrompida":e.getMessage();});}
        finally{try{connection.close();}catch(IOException ignored){}main.post(()->lost(token));}
    }
    private static final int WAVEFORM_PAGE_SIZE = 32;
    private static final int WAVEFORM_MAX_ITEMS = 65536;
    Map<String,byte[]> gridWaveforms = Collections.emptyMap();
    private Map<String,byte[]> stagedWaveforms = new HashMap<>();
    private String waveformRevision = "";
    private int waveformOffset;
    private Runnable retryWaveforms;

    private void resetWaveforms(String revision) {
        if (retryWaveforms != null) main.removeCallbacks(retryWaveforms);
        retryWaveforms = null;
        waveformRevision = revision;
        waveformOffset = 0;
        stagedWaveforms = new HashMap<>();
        gridWaveforms = Collections.unmodifiableMap(stagedWaveforms);
    }

    private void requestWaveforms() {
        if (waveformRevision.isEmpty() || !connected || !mode.equals("director")) return;
        try {
            JSONObject request = new JSONObject().put("revision",waveformRevision).put("offset",waveformOffset);
            sendPacket(11,request,generation);
            if (retryWaveforms != null) main.removeCallbacks(retryWaveforms);
            retryWaveforms = this::requestWaveforms;
            main.postDelayed(retryWaveforms,12_000);
        } catch (JSONException ignored) {}
    }

    private void receiveWaveforms(JSONObject page,Map<String,byte[]> entries,int token) {
        if (token != generation || !connected || !mode.equals("director") || retryWaveforms == null ||
                !RemoteModel.same(waveformRevision,page.optString("revision")) || page.optInt("offset",-1) != waveformOffset) return;
        main.removeCallbacks(retryWaveforms);
        retryWaveforms = null;
        for (Map.Entry<String,byte[]> entry : entries.entrySet()) {
            stagedWaveforms.putIfAbsent(entry.getKey(), entry.getValue());
        }
        if (!entries.isEmpty() && listener != null) listener.onWaveformsChanged();
        waveformOffset += WAVEFORM_PAGE_SIZE;
        if (!page.optBoolean("finished") && waveformOffset < WAVEFORM_MAX_ITEMS) requestWaveforms();
    }

    private void decodeWaveformPage(byte[] payload,int token) {
        if (payload.length > 32773) return;
        try {
            JSONObject page = new JSONObject(new String(payload,5,payload.length-5,java.nio.charset.StandardCharsets.UTF_8));
            JSONArray rows = page.getJSONArray("entries");
            if (rows.length() > WAVEFORM_PAGE_SIZE || !(page.get("finished") instanceof Boolean)) return;
            Map<String,byte[]> entries = new HashMap<>();
            for (int i=0;i<rows.length();i++) {
                JSONObject row=rows.getJSONObject(i);
                String id=UUID.fromString(row.getString("id")).toString().toLowerCase(Locale.ROOT);
                byte[] peaks=android.util.Base64.decode(row.getString("peaks"),android.util.Base64.DEFAULT);
                if (peaks.length != 256) return;
                entries.put(id,peaks);
            }
            main.post(()->receiveWaveforms(page,entries,token));
        } catch (JSONException | IllegalArgumentException ignored) {}
    }

    private void publishNext(int token){
        if(token!=generation)return;JSONObject value=nextState.getAndSet(null);if(value==null)return;
        ++presentationAttempt;
        mainAudioAvailable = value.optBoolean("mainAudioAvailable");
        updateMainAudio();
        if(!RemoteModel.same(RemoteModel.id(value,"project"),RemoteModel.id(state,"project"))){images.evictAll();requestedImages.clear();}
        String revision = mode.equals("director") ? RemoteModel.id(value,"waveformRevision") : "";
        if (!waveformRevision.equals(revision)) {
            resetWaveforms(revision);
            requestWaveforms();
        }
        projectOpening.receive(value);confirmedState=value;state=feedback.receive(receiveBlockFeedback(value),SystemClock.elapsedRealtime());changed();
    }
    private void accessStatus(JSONObject value,int token){
        if (token != generation) return;
        ++presentationAttempt;
        if (!value.optString("mode","").isEmpty() && !value.isNull("mode") && sequence == 0) waitForPresentation(token);
        String newMode = RemoteModel.id(value,"mode");
        if (!mode.equals(newMode)) {
            resetMainAudio();
            resetWaveforms("");
        }
        requiresPin=value.optBoolean("requiresPIN");noticesPin=value.optBoolean("noticesRequiresPIN");mode=newMode;lastError=value.optString("error","");
        if (mode.equals("director") && waveformRevision.isEmpty()) {
            resetWaveforms(RemoteModel.id(state,"waveformRevision"));
            requestWaveforms();
        }
        if(!mode.isEmpty()){status="Conectado";if(subscription!=0)subscribe(subscription);}
        else if(!resumeMode.isEmpty()&&lastError.isEmpty())requestAccess(resumeMode,resumePin);
        else if(!lastError.isEmpty()){resumeMode="";resumePin="";}
        changed();
    }
    private void lost(int token){if(token!=generation||closed)return;++presentationAttempt;resetWaveforms("");resetMainAudio();cancelBlockFeedback();feedback.clear();if(confirmedState!=null)state=confirmedState;connected=false;connecting=false;mode="";status=selected==null?"Desconectado":"Reconectando a "+selected.name+"…";noticeRequests.clear();requestedImages.clear();nextState.set(null);changed();if(active){browse();main.postDelayed(()->{if(token==generation&&selected!=null&&!connected&&!connecting&&active)connect(selected);},2500);}}
    private synchronized void disconnectSocket(){resetMainAudio();Socket s=socket;socket=null;if(s!=null)try{s.close();}catch(IOException ignored){}nextState.set(null);}
    boolean receivesMainAudio() { return receivesMainAudio; }
    void setReceivesMainAudio(boolean enabled) {
        receivesMainAudio = enabled;
        settings.edit().putBoolean("receiveMainAudio", enabled).apply();
        updateMainAudio();
    }
    private void updateMainAudio() {
        if (!active || !connected || !mainAudioAvailable || !(mode.equals("director") || mode.equals("observer"))) {
            resetMainAudio();
            return;
        }
        if (mainAudioSubscription != null && mainAudioSubscription == receivesMainAudio) return;
        mainAudioSubscription = receivesMainAudio;
        mainAudio.setEnabled(receivesMainAudio);
        sendPacket(9, receivesMainAudio, generation);
    }
    private void resetMainAudio() {
        mainAudioAvailable = false;
        mainAudioSubscription = null;
        mainAudio.setEnabled(false);
    }
    void requestAccess(String mode,String pin){waitForPresentation(generation);resumeMode=mode;resumePin=pin;try{sendPacket(5,new JSONObject().put("mode",mode).put("pin",pin),generation);}catch(JSONException e){message(e.getMessage());}}
    void subscribe(int panel){subscription=panel;if(state!=null&&!mode.isEmpty())command("remotePanel",null,panel,null,null,null);}
    void action(String action){command(action,null,0,null,null,null);}
    void action(String action,String target,double value){command(action,target,value,null,null,null);}
    void setOutputRoutes(String project, String song, String track, JSONArray routes) {
        if (!connected || !mode.equals("director") || routes.length() > 64
                || !project.equals(RemoteModel.id(state, "project")) || !song.equals(RemoteModel.id(state, "song"))) return;
        try {
            JSONObject command = RemoteWire.command(state, "setOutputRoutes", track, 0, null, null, null);
            if (command != null) sendPacket(1, command.put("outputRoutes", routes), generation);
        } catch (JSONException error) {
            message("Não foi possível enviar o comando");
        }
    }
    void command(String action,String target,double value,String text,String playlist,Boolean enabled){
        if(!connected||mode.isEmpty()||!RemoteWire.allowed(action,mode,value))return;
        if(RemoteProjectOpening.isOpen(action)&&projectOpening.active())return;
        try{JSONObject command=RemoteWire.command(state,action,target,value,text,playlist,enabled);if(command==null)return;
            if(RemoteProjectOpening.isOpen(action))projectOpening.begin(command,state,SystemClock.elapsedRealtime());
            if(action.equals("noticeSend")){command.put("noticeReceiptRequested",true);String id=command.getString("id");noticeRequests.put(id,SystemClock.elapsedRealtime());main.postDelayed(()->{if(noticeRequests.remove(id)!=null)message("O computador não confirmou o recado. Confira a conexão.");},5000);}
            if(!action.equals("remotePanel")&&!action.equals("requestImage"))cancelBlockFeedback();
            if(action.equals("stop")){
                JSONObject prepared=blockFeedback.stop(state,SystemClock.elapsedRealtime());
                if(prepared!=null){state=prepared;scheduleBlockFeedback(SystemClock.elapsedRealtime());if(listener!=null)listener.onLocalChanged();}
            }
            if(listener!=null)listener.onLocalCommand(command);
            sendPacket(1,command,generation);
            if(feedback.record(state,action,target,value,enabled,SystemClock.elapsedRealtime())){
                if(confirmedState==null)confirmedState=state;state=feedback.overlay(receiveBlockFeedback(confirmedState));if(listener!=null)listener.onLocalChanged();
                int feedbackGeneration=generation;main.postDelayed(()->{if(feedbackGeneration==generation&&confirmedState!=null){state=feedback.receive(receiveBlockFeedback(confirmedState),SystemClock.elapsedRealtime());if(listener!=null)listener.onLocalChanged();}},RemoteFeedback.TIMEOUT+1);
            }
        }catch(Exception e){message("Não foi possível enviar o comando");}
    }
    JSONObject vinhetasDown(int preset,int pad){
        if(!connected||!mode.equals("director")||state==null||state.optJSONObject("vinhetas")==null)return null;
        try{JSONObject command=RemoteWire.command(state,"vinhetasDown",UUID.randomUUID().toString(),0,null,null,null);
            command.put("preset",preset).put("pad",pad);sendPacket(1,command,generation);return command;
        }catch(Exception e){return null;}
    }
    void vinhetasUp(JSONObject press){
        if(press==null||!connected||!mode.equals("director"))return;
        try{JSONObject command=new JSONObject(press.toString());command.put("id",UUID.randomUUID().toString()).put("action","vinhetasUp");command.remove("pad");command.remove("preset");sendPacket(1,command,generation);}catch(Exception ignored){}
    }
    void vinhetasControl(String action,int preset,int pad,double value,Boolean enabled){
        if(!connected||!mode.equals("director")||state==null||state.optJSONObject("vinhetas")==null||preset<0||preset>=6||pad<0||pad>=16)return;
        try{JSONObject command=RemoteWire.command(state,action,null,value,null,null,enabled);command.put("preset",preset).put("pad",pad);sendPacket(1,command,generation);}catch(Exception ignored){}
    }
    void requestImage(String id){if(state==null||id.isEmpty()||images.get(id.toLowerCase(Locale.ROOT))!=null||!requestedImages.add(id.toLowerCase(Locale.ROOT)))return;action("requestImage",id,0);}
    private void sendPacket(int kind,Object json,int token){
        try{writer.execute(()->{if(token!=generation)return;try{Socket s=socket;RemoteCipher keys=cipher;if(s==null||keys==null)return;RemoteWire.writeFrame(s.getOutputStream(),keys.seal(RemoteCipher.join(new byte[]{1},RemoteWire.packet(kind,json))));}catch(Exception e){Socket s=socket;if(s!=null)try{s.close();}catch(IOException ignored){}}});}catch(RejectedExecutionException e){disconnectSocket();}
    }
}
