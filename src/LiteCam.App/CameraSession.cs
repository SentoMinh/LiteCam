using LiteCam.Core;
using System.Diagnostics;
namespace LiteCam.App;
internal sealed class CameraSession(AppSettings settings):IOutputSession {
 BrowserSource? browser;bool opened;long lastFrameCount,lastFpsTick;double currentFps;
 internal string Status {
  get{
   if(browser!=null)return browser.Status;
   if(!opened)return "Stopped";
   NativeCamera.LC_Status(out long frames,out int state);
   long now=Stopwatch.GetTimestamp();
   if(lastFpsTick==0){lastFrameCount=frames;lastFpsTick=now;}
   else{var seconds=Stopwatch.GetElapsedTime(lastFpsTick).TotalSeconds;if(seconds>=0.5){currentFps=(frames-lastFrameCount)/seconds;lastFrameCount=frames;lastFpsTick=now;}}
   return state switch {
    2=>"Video finished",
    <0=>settings.SourceKind=="Camera device"?$"Camera device error 0x{state:X8}":$"Playback error 0x{state:X8}",
    _=>currentFps>0?$"Camera running · {currentFps:F0} FPS":"Camera running"
   };
  }
 }
 public async Task StartAsync(CancellationToken token){
  if(settings.SourceKind=="Video file"){if(!File.Exists(settings.Source))throw new FileNotFoundException("Choose an existing video file.");}
  else if(settings.SourceKind=="Camera device"){if(string.IsNullOrWhiteSpace(settings.CameraDeviceId))throw new InvalidOperationException("Select a camera device first.");}
  else SourceValidation.ReceiverUri(settings.Source);
  token.ThrowIfCancellationRequested();
  opened=true;
  try{
   // The native open is not cancellable. Do not observe the token until it returns, or a
   // rapid mode switch could close the channel before a still-running open re-creates it.
   await Task.Run(()=>NativeCamera.Check(NativeCamera.LC_Open(settings.Width,settings.Height,settings.Fps),"Starting camera — use Install camera first"));
   token.ThrowIfCancellationRequested();
   if(settings.SourceKind=="Video file"){
    await Task.Run(()=>NativeCamera.Check(NativeCamera.LC_Play(Path.GetFullPath(settings.Source),settings.Loop?1:0,settings.Rotation,settings.Mirror?1:0),"Opening video"));
    token.ThrowIfCancellationRequested();
   }else if(settings.SourceKind=="Camera device"){
    await Task.Run(()=>NativeCamera.Check(NativeCamera.LC_PlayDevice(settings.CameraDeviceId,settings.Rotation,settings.Mirror?1:0),"Opening camera device"));
    token.ThrowIfCancellationRequested();
   }else {browser=new BrowserSource(settings);await browser.StartAsync(token);}
  }catch{
   try{if(opened){opened=false;await Task.Run(()=>NativeCamera.LC_Close());}}catch{}
   throw;
  }
 }
 public async Task StopAsync(){
  try{if(browser!=null){await browser.StopAsync();browser=null;}}
  finally{if(opened){opened=false;await Task.Run(()=>NativeCamera.Check(NativeCamera.LC_Close(),"Stopping camera"));}}
 }
}
