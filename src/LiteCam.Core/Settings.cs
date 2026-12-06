using System.Text.Json;
namespace LiteCam.Core;
public enum OutputMode { Camera, Osc }
public sealed class AppSettings {
 public OutputMode Mode {get;set;}
 public string SourceKind {get;set;}="Video file";
 public string Source {get;set;}="";
 public string VideoPath {get;set;}="";
 public string ReceiverUrl {get;set;}="";
 public string CameraDeviceId {get;set;}="";
 public string CameraDeviceName {get;set;}="";
 public int Width {get;set;}=640;
 public int Height {get;set;}=480;
 public int Fps {get;set;}=30;
 public bool Loop {get;set;}=true;
 public bool Mirror {get;set;}
 public int Rotation {get;set;}
 public bool Preview {get;set;}
 public string PhoneAddress {get;set;}="";
 public int ListenPort {get;set;}=49983;
 public string DestinationAddress {get;set;}="127.0.0.1";
 public int DestinationPort {get;set;}=9000;
 public float[] Neutral {get;set;}=new float[102];
 public void Normalize(){
  if((Width!=640||Height!=480)&&(Width!=1280||Height!=720)&&(Width!=1920||Height!=1080)&&(Width!=3840||Height!=2160)){Width=640;Height=480;}
  if(Fps!=15&&Fps!=30&&Fps!=60) Fps=30;
  if(Rotation is not (0 or 90 or 180 or 270))Rotation=0;
  if(!Enum.IsDefined(Mode))Mode=OutputMode.Camera;
  if(SourceKind is not ("Video file" or "Camera device" or "VDO.Ninja" or "Phone video"))SourceKind="Video file";
  Source??="";VideoPath??="";ReceiverUrl??="";CameraDeviceId??="";CameraDeviceName??="";PhoneAddress??="";DestinationAddress??="127.0.0.1";
  if(ListenPort is <1 or >65535)ListenPort=49983;if(DestinationPort is <1 or >65535)DestinationPort=9000;
  if(Neutral==null||Neutral.Length!=102||Neutral.Any(v=>!float.IsFinite(v)||v<0||v>=1))Neutral=new float[102];
 }
}
public sealed class SettingsStore(string path){
 public string Path {get;}=path;
 public AppSettings Load(out string? warning){
  warning=null;if(!File.Exists(Path))return new();
  try{var value=JsonSerializer.Deserialize<AppSettings>(File.ReadAllText(Path))??throw new JsonException();value.Normalize();return value;}
  catch(Exception e) when(e is IOException or UnauthorizedAccessException or JsonException){warning="Saved settings could not be read; defaults loaded.";return new();}
 }
 public void Save(AppSettings value){value.Normalize();Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path)!);var temp=Path+".tmp";File.WriteAllText(temp,JsonSerializer.Serialize(value,new JsonSerializerOptions{WriteIndented=true}));File.Move(temp,Path,true);}
}
