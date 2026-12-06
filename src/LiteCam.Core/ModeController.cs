namespace LiteCam.Core;
public interface IOutputSession { Task StartAsync(CancellationToken token); Task StopAsync(); }
public sealed class ModeController {
 readonly SemaphoreSlim gate=new(1,1); IOutputSession? active;
 public bool IsRunning=>active!=null;
 public async Task SwitchAsync(IOutputSession? next,CancellationToken token=default){
  await gate.WaitAsync(token);
  try{
   var old=active;active=null;if(old!=null)await old.StopAsync();
   if(next==null)return;
   try{await next.StartAsync(token);active=next;}
   catch{try{await next.StopAsync();}catch{}throw;}
  }finally{gate.Release();}
 }
 public Task StopAsync()=>SwitchAsync(null);
}
