using LiteCam.Core;
using System.Diagnostics;
using System.Text.Json;
namespace LiteCam.App;
internal static class Smoke {
 internal static void RunBrowser(string[] args){
  int seconds=10;int at=Array.IndexOf(args,"--seconds");if(at>=0&&at+1<args.Length)seconds=int.Parse(args[at+1]);
  using var shell=new Form{ShowInTaskbar=false,StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000)};
  shell.Shown+=async(_,_)=>{
   Directory.CreateDirectory("artifacts");var source=new BrowserSource(new AppSettings(),true);using var process=Process.GetCurrentProcess();var cpu=process.TotalProcessorTime;var watch=Stopwatch.StartNew();
   try{
    await source.StartAsync(CancellationToken.None);var samples=new List<object>();var cpuBefore=new Dictionary<int,double>();double browserCpu=0;long browserPeakMemory=0;
    for(int second=0;second<seconds;second++){
     await Task.Delay(1000);long memory=0;foreach(int id in source.ProcessIds){try{using var child=Process.GetProcessById(id);double used=child.TotalProcessorTime.TotalSeconds;browserCpu+=used-cpuBefore.GetValueOrDefault(id);cpuBefore[id]=used;memory+=child.WorkingSet64;}catch(ArgumentException){}}
     browserPeakMemory=Math.Max(browserPeakMemory,memory);process.Refresh();if(second%10==0||second==seconds-1)samples.Add(new{second,frames=source.Frames,appMB=process.WorkingSet64/1048576d,browserMB=memory/1048576d});
    }
    long frames=source.Frames;string status=source.Status;var ids=source.ProcessIds;await source.StopAsync();await Task.Delay(1500);int remaining=ids.Count(id=>{try{using var p=Process.GetProcessById(id);return !p.HasExited;}catch(ArgumentException){return false;}});process.Refresh();
    var result=new{frames,status,seconds=watch.Elapsed.TotalSeconds,appCpuPercent=(process.TotalProcessorTime-cpu).TotalSeconds/watch.Elapsed.TotalSeconds/Environment.ProcessorCount*100,browserCpuPercent=browserCpu/watch.Elapsed.TotalSeconds/Environment.ProcessorCount*100,appMemoryMB=process.WorkingSet64/1048576d,browserPeakMemoryMB=browserPeakMemory/1048576d,browserProcessesAfterStop=remaining,samples};
    File.WriteAllText("artifacts/browser-smoke.json",JsonSerializer.Serialize(result,new JsonSerializerOptions{WriteIndented=true}));Environment.ExitCode=frames>=seconds*10&&remaining==0?0:1;
   }
   catch(Exception e){File.WriteAllText("artifacts/browser-smoke.json",e.ToString());Environment.ExitCode=1;await source.StopAsync();}
   finally{shell.Close();}
  };
  Application.Run(shell);
 }
}
