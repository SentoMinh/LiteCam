using LiteCam.Core;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;
using System.Text.Json;
namespace LiteCam.App;
// Diagnostic mode publishes only a generated canvas. It never requests a physical camera/microphone.
internal static class VdoSmoke {
 internal static void Run(){
  using var shell=new Form{ShowInTaskbar=false,StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000),Size=new Size(640,480)};
  shell.Shown+=async(_,_)=>{
   Directory.CreateDirectory("artifacts");using var publisher=new WebView2{Dock=DockStyle.Fill};shell.Controls.Add(publisher);
   string id="litecamtest"+Guid.NewGuid().ToString("N");var receiver=new BrowserSource(new AppSettings{Source="https://vdo.ninja/?view="+id+"&cleanoutput&noaudio"},diagnosticOnly:true);
   try{
    var env=await CoreWebView2Environment.CreateAsync(null,Path.Combine(Path.GetTempPath(),"LiteCam-synthetic-publisher"),new CoreWebView2EnvironmentOptions("--disable-background-timer-throttling --disable-renderer-backgrounding --autoplay-policy=no-user-gesture-required"));
    await publisher.EnsureCoreWebView2Async(env);publisher.CoreWebView2.PermissionRequested+=(_,e)=>e.State=CoreWebView2PermissionState.Deny;publisher.CoreWebView2.IsMuted=true;
    await publisher.CoreWebView2.AddScriptToExecuteOnDocumentCreatedAsync("""
    (()=>{if(location.hostname!=='vdo.ninja')return;
      const canvas=document.createElement('canvas');canvas.width=640;canvas.height=480;const ctx=canvas.getContext('2d');let n=0;
      setInterval(()=>{ctx.fillStyle=n++%2?'#e6532c':'#2ab579';ctx.fillRect(0,0,640,480);ctx.fillStyle='#fff';ctx.fillText('LiteCam synthetic test '+n,40,40);},33);
      const device={deviceId:'litecam-synthetic',kind:'videoinput',label:'LiteCam synthetic canvas',groupId:'litecam-test',toJSON(){return {...this};}};
      navigator.mediaDevices.enumerateDevices=async()=>[device];
      navigator.mediaDevices.getUserMedia=async()=>canvas.captureStream(30);
    })();
    """);
    publisher.CoreWebView2.Navigate("https://vdo.ninja/?push="+id+"&webcam&autostart&ad=0&width=640&height=480&fps=30");
    await receiver.StartAsync(CancellationToken.None);await Task.Delay(45000);
    var detail=await publisher.CoreWebView2.ExecuteScriptAsync("JSON.stringify({videos:[...document.querySelectorAll('video')].map(v=>({ready:v.readyState,width:v.videoWidth,paused:v.paused})),text:document.body.innerText.slice(0,1200)})");
    File.WriteAllText("artifacts/vdo-smoke.json",JsonSerializer.Serialize(new{frames=receiver.Frames,status=receiver.Status,publisher=detail},new JsonSerializerOptions{WriteIndented=true}));Environment.ExitCode=receiver.Frames>100?0:1;
   }catch(Exception e){File.WriteAllText("artifacts/vdo-smoke.json",e.ToString());Environment.ExitCode=1;}
   finally{await receiver.StopAsync();publisher.Dispose();shell.Close();}
  };Application.Run(shell);
 }
}
