package com.hookdeveloper.catlive.remote;

import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.text.InputFilter;
import android.text.InputType;
import android.view.View;
import android.widget.*;
import org.json.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

import static com.hookdeveloper.catlive.remote.RemoteWidgets.*;

/** Local projection profiles, scoped by access role, output number and stage preset. */
final class RemoteTPPreferences {
    private final MainActivity app;
    private final JSONArray fields;
    private final JSONObject defaults;
    private final Map<String, JSONObject> active = new HashMap<>();

    RemoteTPPreferences(MainActivity app) {
        this.app = app;
        try {
            fields = new JSONArray(asset("StageFields.json"));
            defaults = new JSONObject(asset("StageDefaults.json"));
        } catch (IOException | JSONException ex) { throw new IllegalStateException("Invalid teleprompter resources", ex); }
    }

    private String asset(String name) throws IOException {
        try (InputStream in = app.getAssets().open(name); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] chunk = new byte[4096];
            for (int n; (n = in.read(chunk)) != -1;) out.write(chunk, 0, n);
            return out.toString(StandardCharsets.UTF_8.name());
        }
    }
    private SharedPreferences storage(String role) {
        return app.getSharedPreferences("catlive.remote." + role + ".lyrics", Context.MODE_PRIVATE);
    }
    private JSONObject read(SharedPreferences store, String key) {
        String text = store.getString(key, "");
        try { return text.isEmpty() ? null : new JSONObject(text); }
        catch (JSONException ignored) { return null; }
    }
    private static void put(JSONObject obj,String key,Object value) {
        try { obj.put(key,value); } catch (JSONException ex) { throw new IllegalArgumentException(key,ex); }
    }
    private static JSONObject merge(JSONObject base,JSONObject overrides) {
        JSONObject result = new JSONObject();
        for (JSONObject source : new JSONObject[]{base,overrides}) {
            if (source != null) for (Iterator<String> keys=source.keys();keys.hasNext();) {
                String key=keys.next(); put(result,key,source.opt(key));
            }
        }
        return result;
    }
    private JSONObject preset(SharedPreferences store, String prefix, String name, JSONObject host) {
        JSONObject saved = read(store, prefix + name + ".profile");
        JSONObject result = merge(defaults.optJSONObject(name), saved == null ? host : saved);
        if (saved == null && store.contains(prefix+name)) put(result,"lyricsDisplayMode",store.getString(prefix+name,"page"));
        return result;
    }
    JSONObject current(String role,int index,JSONObject host) {
        String key=role+"/"+index;
        if (!active.containsKey(key)) {
            String prefix="tp"+index+".";
            SharedPreferences store=storage(role);
            String name=store.getString(prefix+"preset","night");
            // Older hosts and users without a local override still receive live style updates.
            if (store.contains(prefix+name+".profile") || store.contains(prefix+name))
                active.put(key,preset(store,prefix,name,host));
            else active.put(key,null);
        }
        JSONObject local=active.get(key);
        return local==null ? host : local;
    }
    private interface SaveField { boolean save(); }
    private static void options(Context c,Spinner spinner,List<String> names) {
        spinner.setAdapter(new ArrayAdapter<>(c,android.R.layout.simple_spinner_dropdown_item,names));
    }
    void edit(String role,int index,JSONObject host,Runnable updated) {
        String prefix="tp"+index+".";
        SharedPreferences store=storage(role);
        String[] names={"night","day"};
        int initial="day".equals(store.getString(prefix+"preset","night"))?1:0;
        JSONObject[] drafts={preset(store,prefix,"night",initial==0?host:null),preset(store,prefix,"day",initial==1?host:null)};
        LinearLayout body=column(app); pad(body,16,8);
        Spinner selector=new Spinner(app);
        options(app,selector,Arrays.asList(RemoteText.ui("Night"),RemoteText.ui("Day")));
        body.addView(selector); selector.setSelection(initial);
        ScrollView scroll=new ScrollView(app); LinearLayout rows=column(app); scroll.addView(rows);
        body.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        List<SaveField> inputs=new ArrayList<>();
        int[] visible={initial};
        Runnable render=()->{
            rows.removeAllViews(); inputs.clear();
            for (int i=0;i<fields.length();i++) {
                JSONObject field=fields.optJSONObject(i);
                if (field!=null) addField(rows,inputs,drafts[visible[0]],field);
            }
            scroll.scrollTo(0,0);
        };
        render.run();
        selector.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            public void onNothingSelected(AdapterView<?> parent) {}
            public void onItemSelected(AdapterView<?> parent,View v,int pos,long id) {
                if (pos==visible[0]) return;
                for (SaveField field:inputs) if (!field.save()) { selector.setSelection(visible[0]);return; }
                visible[0]=pos; render.run();
            }
        });
        AlertDialog dlg=new AlertDialog.Builder(app).setTitle("TP-"+index).setView(body)
            .setNegativeButton(android.R.string.cancel,null).setPositiveButton(android.R.string.ok,null).create();
        dlg.show();
        int screen=app.getResources().getDisplayMetrics().heightPixels;
        if (dlg.getWindow()!=null) dlg.getWindow().setLayout(dlg.getWindow().getAttributes().width,Math.min(dp(690),(int)(screen*.86)));
        dlg.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            for (SaveField field:inputs) if (!field.save()) return;
            SharedPreferences.Editor editor=store.edit().putString(prefix+"preset",names[visible[0]]);
            for (int i=0;i<names.length;i++) editor.putString(prefix+names[i]+".profile",drafts[i].toString());
            editor.apply();
            active.put(role+"/"+index,drafts[visible[0]]); dlg.dismiss(); updated.run();
        });
    }
    private void addField(LinearLayout rows,List<SaveField> edits,JSONObject draft,JSONObject field) {
        String key=field.optString("id"),title=RemoteText.ui(field.optString("title"));
        LinearLayout line=row(app); line.setGravity(android.view.Gravity.CENTER_VERTICAL);
        TextView caption=label(app,title,14,TEXT); line.addView(caption,new LinearLayout.LayoutParams(0,-2,1));
        rows.addView(line,new LinearLayout.LayoutParams(-1,-2));
        switch (field.optString("kind")) {
        case "toggle": {
            CheckBox box=new CheckBox(app);box.setContentDescription(title);box.setChecked(draft.optBoolean(key));
            line.addView(box);edits.add(()->{put(draft,key,box.isChecked());return true;});break;
        }
        case "choice": {
            JSONArray choices=field.optJSONArray("options"); if(choices==null||choices.length()==0)return;
            List<String> labels=new ArrayList<>(),values=new ArrayList<>();
            for(JSONObject option:RemoteModel.list(choices)){labels.add(RemoteText.ui(option.optString("label")));values.add(option.optString("value"));}
            Spinner spinner=new Spinner(app);options(app,spinner,labels);spinner.setContentDescription(title);
            spinner.setSelection(Math.max(0,values.indexOf(draft.optString(key))));
            line.addView(spinner,new LinearLayout.LayoutParams(0,-2,1));
            edits.add(()->{put(draft,key,values.get(spinner.getSelectedItemPosition()));return true;});break;
        }
        case "range": {
            int min=field.optInt("min"),max=field.optInt("max",100);
            SeekBar slider=new SeekBar(app);slider.setMax(max-min);slider.setProgress(draft.optInt(key,min)-min);slider.setContentDescription(title);
            TextView value=label(app,String.valueOf(slider.getProgress()+min),13,TEXT);
            line.addView(slider,new LinearLayout.LayoutParams(0,dp(44),1));line.addView(value);
            slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
                public void onStartTrackingTouch(SeekBar s){} public void onStopTrackingTouch(SeekBar s){}
                public void onProgressChanged(SeekBar s,int pos,boolean user){value.setText(String.valueOf(min+pos));}
            });
            edits.add(()->{put(draft,key,min+slider.getProgress());return true;});break;
        }
        case "color": {
            EditText hex=new EditText(app);hex.setSingleLine();hex.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS);
            hex.setFilters(new InputFilter[]{new InputFilter.LengthFilter(7)});hex.setContentDescription(title);
            hex.setText(String.format(Locale.ROOT,"#%06X",draft.optInt(key)&0xffffff));hex.setSelectAllOnFocus(true);
            line.addView(hex,new LinearLayout.LayoutParams(dp(108),-2));
            edits.add(()->{
                String text=hex.getText().toString().trim();
                if(!text.matches("#?[0-9a-fA-F]{6}")) {hex.setError("#RRGGBB");hex.requestFocus();return false;}
                put(draft,key,Color.parseColor(text.startsWith("#")?text:"#"+text)&0xffffff);return true;
            });break;
        }
        }
    }
}
