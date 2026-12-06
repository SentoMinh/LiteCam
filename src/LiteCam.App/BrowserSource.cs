using LiteCam.Core;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;
using System.Diagnostics;
using System.Text.Json;
namespace LiteCam.App;
internal sealed class BrowserSource(AppSettings settings,bool selfTest=false,bool diagnosticOnly=false):IOutputSession {
 Form? host;WebView2? view;CoreWebView2SharedBuffer? buffer;bool stopped=true;long lastFrame;long frames;long lastFpsFrames,lastFpsTick;double currentFps;
 readonly string nonce=Guid.NewGuid().ToString("N");string detail="Connecting to VDO.Ninja";DateTime nextReload=DateTime.MaxValue;int retries;
 readonly System.Windows.Forms.Timer retry=new(){Interval=1000};
 internal long Frames=>frames;
 internal int[] ProcessIds {get{try{return view?.CoreWebView2?.Environment.GetProcessInfos().Select(p=>p.ProcessId).ToArray()??[];}catch{return [];}}}
 internal string Status {
  get{
   long now=Stopwatch.GetTimestamp();
   if(lastFpsTick==0){lastFpsFrames=frames;lastFpsTick=now;}
   else{var seconds=Stopwatch.GetElapsedTime(lastFpsTick).TotalSeconds;if(seconds>=0.5){currentFps=(frames-lastFpsFrames)/seconds;lastFpsFrames=frames;lastFpsTick=now;}}
   return frames>0&&Stopwatch.GetElapsedTime(lastFrame).TotalSeconds<2?(currentFps>0?$"VDO.Ninja receiving · {currentFps:F0} FPS":"VDO.Ninja receiving"):detail;
  }
 }
 public async Task StartAsync(CancellationToken token){
  var uri=selfTest?new Uri("https://litecam.test/test-source.html"):SourceValidation.ReceiverUri(settings.Source);
  stopped=false;
  host=new Form {ShowInTaskbar=false,FormBorderStyle=FormBorderStyle.None,StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000),Size=new Size(settings.Width,settings.Height)};
  view=new WebView2 {Dock=DockStyle.Fill,DefaultBackgroundColor=Color.Black};host.Controls.Add(view);host.CreateControl();view.CreateControl();
  var options=new CoreWebView2EnvironmentOptions("--disable-background-timer-throttling --disable-renderer-backgrounding --disable-backgrounding-occluded-windows --autoplay-policy=no-user-gesture-required");
  var environment=await CoreWebView2Environment.CreateAsync(null,Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LiteCam","WebView2"),options);
  token.ThrowIfCancellationRequested();await view.EnsureCoreWebView2Async(environment);token.ThrowIfCancellationRequested();
  var core=view.CoreWebView2;core.Settings.AreDevToolsEnabled=false;core.Settings.AreDefaultContextMenusEnabled=false;core.Settings.AreHostObjectsAllowed=false;core.Settings.IsStatusBarEnabled=false;core.Settings.IsWebMessageEnabled=true;core.IsMuted=true;
  core.PermissionRequested+=(_,e)=>e.State=CoreWebView2PermissionState.Deny;
  core.NewWindowRequested+=(_,e)=>e.Handled=true;
  core.DownloadStarting+=(_,e)=>e.Cancel=true;
  core.NavigationStarting+=(_,e)=>{if(!Allowed(e.Uri)){e.Cancel=true;detail="Blocked navigation outside the VDO.Ninja receiver.";}};
  core.ProcessFailed+=(_,_)=>{detail="Browser receiver failed — retrying";nextReload=DateTime.UtcNow.AddSeconds(2);};
  core.NavigationCompleted+=(_,e)=>{if(!e.IsSuccess){detail="Receiver unavailable — retrying";nextReload=DateTime.UtcNow.AddSeconds(Math.Min(30,2<<Math.Min(retries++,4)));}else{nextReload=DateTime.MaxValue;retries=0;detail="Waiting for VDO.Ninja publisher";}};
  if(selfTest)core.SetVirtualHostNameToFolderMapping("litecam.test",AppContext.BaseDirectory,CoreWebView2HostResourceAccessKind.DenyCors);
  buffer=environment.CreateSharedBuffer((ulong)(settings.Width*settings.Height*4));
  core.WebMessageReceived+=Message;
  string config=JsonSerializer.Serialize(new{nonce,width=settings.Width,height=settings.Height,fps=settings.Fps,rotation=settings.Rotation,mirror=settings.Mirror});
  await core.AddScriptToExecuteOnDocumentCreatedAsync("window.__litecamConfig="+config+";\n"+File.ReadAllText(Path.Combine(AppContext.BaseDirectory,"receiver.js")));
  core.Navigate(uri.AbsoluteUri);
  retry.Tick+=Retry;retry.Start();
 }
 bool Allowed(string value)=>Uri.TryCreate(value,UriKind.Absolute,out var uri)&&uri.Scheme=="https"&&uri.Port==443&&uri.UserInfo==""&&(selfTest?uri.Host=="litecam.test":uri.Host is "vdo.ninja" or "www.vdo.ninja");
 void Retry(object? sender,EventArgs e){if(!stopped&&DateTime.UtcNow>=nextReload){nextReload=DateTime.MaxValue;view?.CoreWebView2.Reload();}}
 void Message(object? sender,CoreWebView2WebMessageReceivedEventArgs e){
  if(stopped||buffer==null||view==null||!Allowed(e.Source))return;
  try{
   string raw=e.WebMessageAsJson;if(raw.Length>1024)return;
   using var json=JsonDocument.Parse(raw);var msg=json.RootElement;
   if(!msg.TryGetProperty("nonce",out var n)||n.GetString()!=nonce||!msg.TryGetProperty("type",out var type))return;
   switch(type.GetString()){
    case "ready":view.CoreWebView2.PostSharedBufferToScript(buffer,CoreWebView2SharedBufferAccess.ReadWrite,"{}");break;
    case "frame":
     if(!selfTest&&!diagnosticOnly)NativeCamera.Check(NativeCamera.LC_Publish(buffer.Buffer,settings.Width,settings.Height,settings.Width*4,1,0,0),"Sending browser frame");
     frames++;lastFrame=Stopwatch.GetTimestamp();view.CoreWebView2.PostWebMessageAsString("ack");break;
    case "waiting":detail="Waiting for phone/video publisher — camera goes black after timeout";break;
   }
  }catch(Exception ex) when(ex is JsonException or InvalidOperationException or ArgumentException){detail="Receiver error: "+ex.Message;view?.CoreWebView2.PostWebMessageAsString("ack");}
 }
 public Task StopAsync(){
  stopped=true;retry.Stop();retry.Dispose();
  if(view!=null){try{view.CoreWebView2?.Stop();}catch(InvalidOperationException){}view.Dispose();view=null;}
  buffer?.Dispose();buffer=null;host?.Dispose();host=null;detail="Stopped";
  return Task.CompletedTask;
 }
}
