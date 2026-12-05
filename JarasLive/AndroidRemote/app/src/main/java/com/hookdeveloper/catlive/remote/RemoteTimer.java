package com.hookdeveloper.catlive.remote;

import org.json.JSONObject;
import java.util.Locale;

/** Host-authoritative timer with immediate local feedback for Director commands. */
final class RemoteTimer {
    static final int MAXIMUM_TARGET=99*3600+59*60+59;
    String revision="", pending="", project="";
    long deadline, anchor, runID;
    double remaining;
    boolean running, progressive;
    int targetSeconds;

    void scope(String value) {
        if(project.equals(value))return;
        project=value; revision=""; pending=""; remaining=0; targetSeconds=0;
        running=false; progressive=false; runID++;
    }

    void command(JSONObject command,long now) {
        switch(command.optString("action")) {
            case "timerSetMode":
                if(running)return;
                progressive=command.optInt("value")==0;
                remaining=progressive?0:targetSeconds;
                break;
            case "timerStartProgressive":
                progressive=true; running=true; remaining=0; runID++;
                break;
            case "timerStart":
                progressive=false; running=true; targetSeconds=clamp(command.optInt("value"));
                remaining=targetSeconds; runID++;
                break;
            case "timerStop":
                running=false; remaining=0; runID++;
                break;
            default: return;
        }
        pending=command.optString("id"); deadline=now+3000; anchor=now;
    }

    void receive(JSONObject snapshot,long now) {
        if(snapshot==null)return;
        double next=snapshot.optDouble("remainingSeconds",0);
        if(!Double.isFinite(next))return;
        if(!pending.isEmpty()){
            if(!RemoteModel.same(pending,RemoteModel.id(snapshot,"commandID"))&&now<deadline)return;
            pending="";
        }else if(revision.equals(RemoteModel.id(snapshot,"revision")))return;
        revision=RemoteModel.id(snapshot,"revision");
        progressive="progressive".equals(snapshot.optString("mode"));
        remaining=next; running=snapshot.optBoolean("running");
        targetSeconds=clamp(snapshot.optInt("targetSeconds",targetSeconds)); anchor=now; runID++;
    }

    double value(long now){
        double elapsed=running?Math.max(0,now-anchor)/1000.0:0;
        return remaining+(progressive?elapsed:-elapsed);
    }
    boolean expired(long now){return running&&!progressive&&value(now)<=0;}
    double displaySeconds(long now){return progressive?Math.floor(value(now)):Math.ceil(value(now));}
    private static int clamp(int seconds){return Math.min(MAXIMUM_TARGET,Math.max(0,seconds));}
    static String formatted(double seconds){
        long value=(long)Math.ceil(Double.isFinite(seconds)?Math.max(-359999999,Math.min(359999999,seconds)):0);
        long absolute=Math.abs(value);
        return (value<0?"−":"")+String.format(Locale.US,"%02d:%02d:%02d",absolute/3600,absolute/60%60,absolute%60);
    }
}
