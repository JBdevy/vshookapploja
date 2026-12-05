package com.hookdeveloper.catlive.remote;
import android.graphics.*;import org.json.*;import org.junit.*;import static org.junit.Assert.*;import org.junit.runner.RunWith;import org.robolectric.*;import org.robolectric.annotation.Config;
@RunWith(RobolectricTestRunner.class) @Config(sdk=31,qualifiers="w393dp-h851dp-port")
public class RemoteItemDrawingTest {
 RemoteItemDrawing drawing;
 @Before public void start(){RemoteWidgets.init(org.robolectric.RuntimeEnvironment.getApplication());drawing=new RemoteItemDrawing();drawing.updateWaveforms(java.util.Collections.singletonMap("a",new byte[]{(byte)255,0,(byte)200}));}
 @Test public void missingMediaAndSilentSegmentsAreBlankAndGainScalesRealPeaks(){
  assertTrue(drawing.waveform("missing",300,60,0,1,1).isEmpty());
  assertTrue(drawing.waveform("A",300,60,.4,.1,1).isEmpty());
  Path quieter=drawing.waveform("A",300,60,0,1,.5);
  RectF bounds=new RectF();quieter.computeBounds(bounds,true);assertEquals(30,bounds.height(),.01);
  assertTrue(drawing.waveform("a",300,60,0,1,0).isEmpty());
 }
 @Test public void waveformHasVisibleGeometryAndCachesAcrossTransportTicks(){
  Path path=drawing.waveform("A",300,60,0,1,1);RectF bounds=new RectF();path.computeBounds(bounds,true);assertFalse(path.isEmpty());assertTrue(bounds.width()>290);assertTrue(bounds.height()>40);assertTrue(bounds.top>=0);assertTrue(bounds.bottom<=60);
  for(int i=0;i<100;i++)assertSame(path,drawing.waveform("a",300,60,0,1,1));assertEquals(1,drawing.builds);
  assertNotSame(path,drawing.waveform("A",300,60,.25,.5,1));assertEquals(2,drawing.builds);
 }
 static class CanvasProbe extends Canvas {int waveColor,paths;RectF bounds=new RectF();@Override public void drawPath(Path path,Paint paint){paths++;waveColor=paint.getColor();path.computeBounds(bounds,true);}}
 @Test public void muteAndTrackSoloSilenceGrayTheWaveWithoutRegeneratingIt()throws Exception{
  JSONObject clip=new JSONObject().put("id","A").put("name","Audio"),track=new JSONObject().put("color",0x00ff00).put("nameColor",0xffffff);CanvasProbe canvas=new CanvasProbe();RectF box=new RectF(0,0,300,86);
  drawing.draw(canvas,box,track,clip,0,1);assertEquals(0xbfffffff,canvas.waveColor);assertEquals(1,drawing.builds);assertEquals(1,canvas.paths);
  track.put("silenced",true);drawing.draw(canvas,box,track,clip,0,1);assertEquals(0xff3b3b3b,canvas.waveColor);assertEquals(1,drawing.builds);
  track.put("silenced",false);clip.put("muted",true);drawing.draw(canvas,box,track,clip,0,1);assertEquals(0xff3b3b3b,canvas.waveColor);
  clip.put("muted",false);drawing.draw(canvas,box,track,clip,0,1);assertEquals(0xbfffffff,canvas.waveColor);assertEquals(1,drawing.builds);
 }
 @Test public void compactItemsDoNotDrawWaveOverTheirHeader()throws Exception{
  CanvasProbe canvas=new CanvasProbe();drawing.draw(canvas,new RectF(0,0,100,20),new JSONObject(),new JSONObject().put("id","A"),0,1);assertEquals(0,canvas.paths);assertEquals(0,drawing.builds);
 }
 @Test public void invertedWaveformUsesTheTrackColor()throws Exception{
  JSONObject track=new JSONObject().put("color",0x4688c0).put("nameColor",0xffffff);
  JSONObject clip=new JSONObject().put("id","A").put("name","Audio");
  CanvasProbe canvas=new CanvasProbe();
  drawing.draw(canvas,new RectF(0,0,160,80),track,clip,0,1,true,true);
  assertEquals(0xff4688c0,canvas.waveColor);
  track.put("silenced",true);
  drawing.draw(canvas,new RectF(0,0,160,80),track,clip,0,1,true,true);
  assertEquals(0xff3b3b3b,canvas.waveColor);
 }
 @Test public void zoomCacheIsBounded(){for(int i=0;i<300;i++)drawing.waveform("A",100+i,60,0,1,1);assertEquals(96,drawing.waves.size());}
}
