using System.Diagnostics;
using System.Text.Json;
namespace LiteCam.App;
// Measures the bridge decode/transform path without registering a virtual camera.
// It never replaces the installed-camera or consumer verification in docs/verification.md.
internal static class NativeSmoke {
 internal static void Run(string[] args){
  int seconds=10;int at=Array.IndexOf(args,"--seconds");if(at>=0&&at+1<args.Length)seconds=Math.Clamp(int.Parse(args[at+1]),3,300);
  int width=640,height=480;at=Array.IndexOf(args,"--width");if(at>=0&&at+1<args.Length)width=int.Parse(args[at+1]);at=Array.IndexOf(args,"--height");if(at>=0&&at+1<args.Length)height=int.Parse(args[at+1]);int fps=30;at=Array.IndexOf(args,"--fps");if(at>=0&&at+1<args.Length)fps=int.Parse(args[at+1]);
  string? video=null;at=Array.IndexOf(args,"--video");if(at>=0&&at+1<args.Length)video=args[at+1];
  if(video==null){var candidate=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),"SystemApps","Microsoft.Windows.CloudExperienceHost_cw5n1h2txyewy","media","oobe-intro.mp4");if(File.Exists(candidate))video=candidate;}
  if(video==null||!File.Exists(video)){Console.Error.WriteLine("Pass --video <file> or install the Windows 11 OOBE sample.");Environment.ExitCode=2;return;}
  string dir=Path.Combine(Path.GetTempPath(),"LiteCam-benchmark");Directory.CreateDirectory(dir);
  string frames=Path.Combine(dir,"frames.bin");
  using(var file=File.Open(frames,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.Read)){if(file.Length<66355264)file.SetLength(66355264);}
  Environment.SetEnvironmentVariable("LITECAM_FRAMES_DIR",dir);
  Environment.SetEnvironmentVariable("LITECAM_NO_VCAM","1");
  Directory.CreateDirectory("artifacts");
  var process=Process.GetCurrentProcess();var cpu=process.TotalProcessorTime;var watch=Stopwatch.StartNew();var samples=new List<object>();long copies=0;
  try{
   NativeCamera.Check(NativeCamera.LC_Open(width,height,fps),"Opening benchmark camera");
   NativeCamera.Check(NativeCamera.LC_Play(Path.GetFullPath(video),1,0,0),"Opening benchmark video");
   IntPtr preview=System.Runtime.InteropServices.Marshal.AllocHGlobal(width*height*4);
   try{
    for(int second=0;second<seconds;second++){
     Thread.Sleep(1000);
     NativeCamera.LC_Status(out long frameCount,out int state);
     if(NativeCamera.LC_CopyLatest(preview,width*height*4)>=0)copies++;
     process.Refresh();
     if(second%5==0||second==seconds-1)samples.Add(new{second,frames=frameCount,state,appMB=process.WorkingSet64/1048576d});
    }
   }finally{System.Runtime.InteropServices.Marshal.FreeHGlobal(preview);}
   NativeCamera.LC_StopPlayer();NativeCamera.LC_Close();
   process.Refresh();
   var result=new{seconds=watch.Elapsed.TotalSeconds,width,height,fps,appCpuPercent=(process.TotalProcessorTime-cpu).TotalSeconds/watch.Elapsed.TotalSeconds/Environment.ProcessorCount*100,appMemoryMB=process.WorkingSet64/1048576d,previewCopies=copies,samples,video};
   File.WriteAllText(Path.Combine("artifacts","native-smoke.json"),JsonSerializer.Serialize(result,new JsonSerializerOptions{WriteIndented=true}));
   Environment.ExitCode=copies>0?0:1;
  }catch(Exception e){File.WriteAllText(Path.Combine("artifacts","native-smoke.json"),e.ToString());NativeCamera.LC_Close();Environment.ExitCode=1;}
 }
}
