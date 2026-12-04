package com.hookdeveloper.catlive.remote;

import android.app.AlertDialog;
import android.widget.*;
import java.util.*;
import org.json.*;
import static com.hookdeveloper.catlive.remote.RemoteWidgets.*;

/** Editor for the host setlist. Queue options and per-region Init use the same wire values on every client. */
final class RemoteQueueSettings {
    private RemoteQueueSettings() {}
    private static final class Leads {
        final List<String> labels = new ArrayList<>();
        final List<Integer> codes = new ArrayList<>();
        Leads(boolean region) {
            if (region) add(0,"0 s");
            for (int i=1; i<=(region?10:5); i++) {
                add(2*i-1,i+" s");
                if (i<=5) add(2*i,i+" "+RemoteText.ui(i==1?"bar":"bars"));
            }
            if (!region) add(11,RemoteText.ui("Next"));
        }
        void add(int code,String label) { codes.add(code);labels.add(label); }
        Spinner spinner(MainActivity app,int selected) {
            Spinner menu=new Spinner(app);
            menu.setAdapter(new ArrayAdapter<>(app,android.R.layout.simple_spinner_dropdown_item,labels));
            menu.setSelection(Math.max(0,codes.indexOf(selected)));
            return menu;
        }
    }
    static void region(MainActivity app,JSONObject region) {
        String id=RemoteModel.id(region,"sourceRegionId");
        final String source=id.isEmpty()?RemoteModel.id(region,"id"):id;
        if (!region.has("initSelection")) return;
        boolean editable=app.remote.mode.equals("director");
        int initial=region.optInt("initSelection",1);
        Leads leads=new Leads(true);
        Spinner picker=leads.spinner(app,initial);picker.setEnabled(editable);
        LinearLayout body=column(app);pad(body,16,10);body.addView(label(app,region.optString("name"),16,TEXT));body.addView(picker);
        AlertDialog.Builder dialog=new AlertDialog.Builder(app).setTitle("Config Init").setView(body)
            .setNegativeButton(android.R.string.cancel,null);
        if (editable) dialog.setPositiveButton(android.R.string.ok,(d,w)->{
            int code=leads.codes.get(picker.getSelectedItemPosition());
            if (code!=initial) app.remote.action("setRegionInit",source,code);
        });
        dialog.show();
    }
    private static CheckBox option(MainActivity app,LinearLayout body,String title,boolean checked) {
        CheckBox item=new CheckBox(app);item.setText(RemoteText.ui(title));item.setChecked(checked);body.addView(item);return item;
    }
    static void show(MainActivity app) {
        JSONObject state=app.state;
        if (state==null || !state.has("subplayLead")) return;
        boolean edit=app.remote.mode.equals("director");
        LinearLayout body=column(app);pad(body,16,8);
        boolean oldBlock=state.optBoolean("regionAutoUntilBlockEnd");
        boolean oldPrepare=state.optBoolean("prepareOnly"),oldAuto=state.optBoolean("automaticSubplay");
        int oldLead=state.optInt("subplayLead",1);
        CheckBox block=option(app,body,"Run queue until the end of the block",oldBlock);
        CheckBox prepare=option(app,body,"Without playback",oldPrepare);
        LinearLayout sub=column(app);body.addView(sub);
        CheckBox auto=option(app,sub,"Automatic Subplay",oldAuto);
        sub.addView(label(app,"Start before the end",14,TEXT));
        Leads leads=new Leads(false);Spinner lead=leads.spinner(app,oldLead);sub.addView(lead);
        Set<String> selected=new HashSet<>();JSONArray ids=state.optJSONArray("subplayTracks");
        if (ids!=null) for(int i=0;i<ids.length();i++) selected.add(ids.optString(i).toLowerCase(Locale.ROOT));
        List<String> trackIds=new ArrayList<>(),trackNames=new ArrayList<>();
        for (JSONObject t:RemoteModel.list(RemoteModel.array(state,"subplayChoices"))) {
            trackIds.add(RemoteModel.id(t,"id"));trackNames.add(t.optString("name"));
        }
        boolean[] tracks=new boolean[trackIds.size()];
        for (int i=0;i<tracks.length;i++) tracks[i]=selected.contains(trackIds.get(i).toLowerCase(Locale.ROOT));
        android.widget.Button choose=new android.widget.Button(app);choose.setText(RemoteText.ui("Choose tracks"));sub.addView(choose);
        choose.setOnClickListener(v->{
            boolean[] draft=tracks.clone();
            new AlertDialog.Builder(app).setTitle(RemoteText.ui("Choose tracks"))
                .setMultiChoiceItems(trackNames.toArray(new String[0]),draft,(d,i,on)->draft[i]=on)
                .setNegativeButton(android.R.string.cancel,null)
                .setPositiveButton(android.R.string.ok,(d,w)->System.arraycopy(draft,0,tracks,0,tracks.length)).show();
        });
        Runnable refresh=()->{
            sub.setVisibility(prepare.isChecked()?android.view.View.GONE:android.view.View.VISIBLE);
            lead.setEnabled(edit && auto.isChecked());choose.setEnabled(edit && auto.isChecked() && tracks.length>0);
        };
        block.setEnabled(edit);prepare.setEnabled(edit);auto.setEnabled(edit);
        prepare.setOnCheckedChangeListener((box,on)->refresh.run());auto.setOnCheckedChangeListener((box,on)->refresh.run());refresh.run();
        ScrollView scroll=new ScrollView(app);scroll.addView(body);
        AlertDialog.Builder dialog=new AlertDialog.Builder(app).setTitle("AUTO").setView(scroll)
            .setNegativeButton(android.R.string.cancel,null);
        if(edit) dialog.setPositiveButton(android.R.string.ok,(d,w)->{
            if(block.isChecked()!=oldBlock) app.remote.action("setQueueBlockEnd",null,block.isChecked()?1:0);
            if(prepare.isChecked()!=oldPrepare) app.remote.action("setPrepareOnly",null,prepare.isChecked()?1:0);
            if(!prepare.isChecked()) {
                if(auto.isChecked()!=oldAuto) app.remote.action("setAutoSubplay",null,auto.isChecked()?1:0);
                int code=leads.codes.get(lead.getSelectedItemPosition());
                if(code!=oldLead) app.remote.action("setSubplayLead",null,code);
                for(int i=0;i<tracks.length;i++) if(tracks[i]!=selected.contains(trackIds.get(i).toLowerCase(Locale.ROOT)))
                    app.remote.action("setSubplayTrack",trackIds.get(i),tracks[i]?1:0);
            }
        });
        dialog.show();
    }
}
