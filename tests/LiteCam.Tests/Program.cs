using LiteCam.Core;
using System.Buffers.Binary;
using System.Net;
using System.Net.Sockets;
using System.Text;

int checks = 0;
void Check(bool ok, string name) { if (!ok) throw new Exception(name); checks++; Console.WriteLine("PASS " + name); }
Check(FaceProtocol.TryParse(Encoding.UTF8.GetBytes("jawOpen-100|eyeBlink_L-50|mouthSmile_R-25|=head#0,0,0|"), out var face), "parse iFacialMocap");
var packet = FaceProtocol.Encode(face);
Check(Encoding.ASCII.GetString(packet,0,17)=="/tracking/face/v1" && packet[20]==44 && packet[21]==98, "OSC address/type");
Check(BinaryPrimitives.ReadInt32BigEndian(packet.AsSpan(24,4))==102 && packet.Length==132, "OSC blob size and alignment");
Check(packet[28+36]==255 && packet[28+9]==128 && packet[28+70]==64 && packet[28+10]==0, "independent known expression indices");
foreach(var bad in new[]{"jawOpen-NaN", "jawOpen-Infinity", "jawOpen-no", "nonsense", "jawOpen-50|eyeBlink_L-NaN"}) Check(!FaceProtocol.TryParse(Encoding.UTF8.GetBytes(bad),out _), "reject " + bad);
Check(FaceProtocol.TryParse(Encoding.UTF8.GetBytes("jawOpen-300|eyeBlink_L--4"),out face) && face[36]==1 && face[9]==0,"clamp finite values");
Check(FaceProtocol.TryParse(Encoding.UTF8.GetBytes("jawRight-100|jawLeft-50|mouthRight-75|eyeBlinkLeft-20"),out face)&&face[37]==1&&face[38]==0.5f&&face[66]==0.75f&&face[68]==0.75f&&face[9]==0.2f,"preserve unsuffixed jaw/mouth names and accept ARKit eye alias");
foreach(var bad in new[]{"file:///C:/test.mp4","https://evil.example/?view=x","https://vdo.ninja.evil.example/?view=x","https://vdo.ninja/?push=x","https://user@vdo.ninja/?view=x","https://vdo.ninja:444/?view=x"}){bool rejected=false;try{SourceValidation.ReceiverUri(bad);}catch(ArgumentException){rejected=true;}Check(rejected,"reject unsafe receiver "+bad);}
Check(SourceValidation.ReceiverUri("https://vdo.ninja/?view=abc&password=xyz").Host=="vdo.ninja","valid receiver URL");
Check(!FaceProtocol.TryParse(new byte[20000],out _),"bound phone datagram size");
var folder=Path.Combine(Path.GetTempPath(),"LiteCam-tests-"+Guid.NewGuid());Directory.CreateDirectory(folder);
var store=new SettingsStore(Path.Combine(folder,"settings.json"));
var settings=new AppSettings { Source="C:\\動画\\test.mp4", Mode=OutputMode.Osc, PhoneAddress="127.0.0.1" };store.Save(settings);
Check(store.Load(out _).Source==settings.Source && store.Load(out _).Mode==OutputMode.Osc,"persist independent settings/unicode");
settings.SourceKind="Camera device";settings.CameraDeviceId="\\\\?\\test-camera";settings.CameraDeviceName="Test Camera";store.Save(settings);var deviceSettings=store.Load(out _);Check(deviceSettings.SourceKind=="Camera device"&&deviceSettings.CameraDeviceId==settings.CameraDeviceId&&deviceSettings.CameraDeviceName=="Test Camera","persist camera device selection");
File.WriteAllText(store.Path,"{broken"); Check(store.Load(out var warning).Width==640 && warning!=null,"recover corrupt settings");
File.WriteAllText(store.Path,"{\"Width\":99999,\"Height\":1,\"Fps\":0}");Check(store.Load(out _).Width==640,"validate persisted profile");
File.WriteAllText(store.Path,"{\"Width\":1920,\"Height\":1080,\"Fps\":30}");Check(store.Load(out _).Width==1920,"accept Full HD profile");
File.WriteAllText(store.Path,"{\"Width\":3840,\"Height\":2160,\"Fps\":15}");Check(store.Load(out _).Height==2160,"accept 4K profile");
File.WriteAllText(store.Path,"{\"Width\":1280,\"Height\":720,\"Fps\":60}");Check(store.Load(out _).Fps==60,"accept 60 FPS profile");
var log=new List<string>();var controller=new ModeController();
await controller.SwitchAsync(new Fake("camera",log));await controller.SwitchAsync(new Fake("osc",log));
Check(string.Join(",",log)=="camera:start,camera:stop,osc:start","stop before mode start");
try {await controller.SwitchAsync(new Fake("bad",log,true));}catch(InvalidOperationException){}
Check(!controller.IsRunning && log[^1]=="bad:stop","failed startup cleanup");
await controller.StopAsync();
using var sink=new UdpClient(new IPEndPoint(IPAddress.Loopback,0));
using var port=new UdpClient(new IPEndPoint(IPAddress.Loopback,0));int input=((IPEndPoint)port.Client.LocalEndPoint!).Port;port.Dispose();
settings=new AppSettings {PhoneAddress="127.0.0.1",ListenPort=input,DestinationPort=((IPEndPoint)sink.Client.LocalEndPoint!).Port};
var osc=new OscSession(settings);await osc.StartAsync(CancellationToken.None);
using var sender=new UdpClient();await sender.SendAsync(Encoding.UTF8.GetBytes("jawOpen-100|eyeBlink_L-0"),new IPEndPoint(IPAddress.Loopback,input));
using(var timeout=new CancellationTokenSource(3000)){var received=await sink.ReceiveAsync(timeout.Token);Check(received.Buffer[64]==255,"real UDP expression forwarding");}
using(var timeout=new CancellationTokenSource(3000)){bool neutral=false;while(!neutral){var received=await sink.ReceiveAsync(timeout.Token);neutral=received.Buffer.AsSpan(28,102).ToArray().All(v=>v==0);}Check(neutral,"neutral after phone timeout");}
await osc.StopAsync();while(sink.Available>0) await sink.ReceiveAsync();await Task.Delay(150);Check(sink.Available==0,"OSC silent after stop");
Directory.Delete(folder,true);Console.WriteLine($"{checks} checks passed");

sealed class Fake(string name,List<string> log,bool fail=false):IOutputSession {
 public Task StartAsync(CancellationToken token){log.Add(name+":start");if(fail)throw new InvalidOperationException();return Task.CompletedTask;}
 public Task StopAsync(){log.Add(name+":stop");return Task.CompletedTask;}
}
