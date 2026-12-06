using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Text;
namespace LiteCam.Core;
public sealed class OscSession(AppSettings settings):IOutputSession {
 UdpClient? receiver,sender;CancellationTokenSource? cancel;Task? worker;float[]? latest;
 long lastReceived;long received,sent;volatile string status="Stopped";
 public string Status=>status;
 public long Received=>Interlocked.Read(ref received);
 public long Sent=>Interlocked.Read(ref sent);
 public void Calibrate(){var value=Volatile.Read(ref latest);if(value!=null)settings.Neutral=value.Select(x=>Math.Min(x,0.95f)).ToArray();}
 public void ResetCalibration()=>settings.Neutral=new float[102];
 public async Task StartAsync(CancellationToken token){
  if(!IPAddress.TryParse(settings.PhoneAddress,out var phone)||phone.AddressFamily!=AddressFamily.InterNetwork)throw new ArgumentException("Enter the iPhone's IPv4 address (Wi-Fi settings). Only that device will be accepted.");
  if(!IPAddress.TryParse(settings.DestinationAddress,out var destination)||destination.AddressFamily!=AddressFamily.InterNetwork)throw new ArgumentException("Enter a valid OSC destination IPv4 address.");
  token.ThrowIfCancellationRequested();
  try{
   receiver=new UdpClient(AddressFamily.InterNetwork);receiver.Client.ExclusiveAddressUse=true;
   if(OperatingSystem.IsWindows())receiver.Client.IOControl(unchecked((int)0x9800000C),new byte[4],null); // Ignore ICMP reset from optional phone handshake.
   try{receiver.Client.Bind(new IPEndPoint(IPAddress.Any,settings.ListenPort));}
   catch(SocketException e){await StopAsync();throw new InvalidOperationException($"UDP port {settings.ListenPort} is already in use. Close the other OSC receiver or choose a different receive port.",e);}
   sender=new UdpClient();sender.Connect(destination,settings.DestinationPort);cancel=new CancellationTokenSource();
   // Documented v1 handshake. Set the destination manually in the phone app when using a custom listen port.
   await receiver.SendAsync(Encoding.ASCII.GetBytes("iFacialMocap_sahuasouryya9218sauhuiayeta91555dy3719"),new IPEndPoint(phone,49983),token);
   status="Waiting for iPhone expressions";worker=RunAsync(phone,cancel.Token);
  }catch{await StopAsync();throw;}
 }
 async Task RunAsync(IPAddress phone,CancellationToken token){
  var read=ReceiveAsync(phone,token);
  try{
   using var timer=new PeriodicTimer(TimeSpan.FromMilliseconds(1000d/30));bool wasLive=false;
   while(await timer.WaitForNextTickAsync(token)){
    var face=Volatile.Read(ref latest);bool live=face!=null&&Stopwatch.GetElapsedTime(Interlocked.Read(ref lastReceived)).TotalSeconds<1;
    if(live){var output=new float[102];var neutral=settings.Neutral;for(int i=0;i<102;i++)output[i]=Math.Clamp((face![i]-neutral[i])/(1-neutral[i]),0,1);await sender!.SendAsync(FaceProtocol.Encode(output),token);Interlocked.Increment(ref sent);status="Sending facial expressions to VRChat";}
    else if(wasLive){await sender!.SendAsync(FaceProtocol.Encode(new float[102]),token);status="Phone disconnected - neutral sent";}
    wasLive=live;
   }
  }catch(OperationCanceledException){}catch(Exception e){status="OSC error: "+e.Message;cancel?.Cancel();}
  finally{cancel?.Cancel();try{await read;}catch(OperationCanceledException){}}
 }
 async Task ReceiveAsync(IPAddress phone,CancellationToken token){
  try{while(!token.IsCancellationRequested){var packet=await receiver!.ReceiveAsync(token);if(!packet.RemoteEndPoint.Address.Equals(phone))continue;if(FaceProtocol.TryParse(packet.Buffer,out var face)){Volatile.Write(ref latest,face);Interlocked.Exchange(ref lastReceived,Stopwatch.GetTimestamp());Interlocked.Increment(ref received);}}}
  catch(OperationCanceledException){}catch(Exception e){status="Receiver error: "+e.Message;cancel?.Cancel();}
 }
 public async Task StopAsync(){
  cancel?.Cancel();if(worker!=null)await worker;worker=null;
  if(sender!=null){try{await sender.SendAsync(FaceProtocol.Encode(new float[102]));}catch(Exception){}sender.Dispose();sender=null;}
  receiver?.Dispose();receiver=null;cancel?.Dispose();cancel=null;latest=null;status="Stopped";
 }
}
