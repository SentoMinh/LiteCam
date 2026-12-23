using System.Runtime.InteropServices;
using System.Text;
namespace LiteCam.App;
internal sealed record CameraDevice(string Name, string Id);
internal static class NativeCamera {
 const string Dll="LiteCamBridge.dll";
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Open(int width,int height,int fps);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Publish(IntPtr pixels,int width,int height,int stride,int rgba,int rotation,int mirror);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode)]internal static extern int LC_Play(string path,int loop,int rotation,int mirror);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_EnsureCamera();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_ShutdownCamera();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_DeviceCount();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode)]internal static extern int LC_DeviceName(int index,StringBuilder name,int capacity);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode)]internal static extern int LC_DeviceId(int index,StringBuilder id,int capacity);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode)]internal static extern int LC_PlayDevice(string id,int rotation,int mirror);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_StopPlayer();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Close();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_CopyLatest(IntPtr destination,int capacity);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Status(out long frames,out int playerState);
 internal static CameraDevice[] Devices(){
  int count=LC_DeviceCount();
  if(count<=0)return [];
  var value=new List<CameraDevice>();
  for(int i=0;i<count;i++){
   var name=new StringBuilder(512);var id=new StringBuilder(1024);
   if(LC_DeviceName(i,name,name.Capacity)<0||LC_DeviceId(i,id,id.Capacity)<0)continue;
   if(name.Length>0)value.Add(new CameraDevice(name.ToString(),id.ToString()));
  }
  return value.ToArray();
 }
 internal static void Check(int hr,string action){if(hr<0){string message=Marshal.GetExceptionForHR(hr)?.Message??"Unknown error";if(hr==unchecked((int)0x80070002))message+=" The camera is not installed; press Install & start.";if(hr==unchecked((int)0x80070003))message+=" The camera data folder or file is missing; press Install & start to repair.";if(hr==unchecked((int)0x80070005))message+=" Allow camera access in Windows Settings > Privacy & security > Camera, or press Install & start to repair.";if(hr==unchecked((int)0x8007007A))message+=" The camera data file is out of date; run Repair camera.";if(hr==unchecked((int)0x80070020))message+=" Close apps using the LiteCam camera and retry.";throw new InvalidOperationException($"{action} failed (0x{hr:X8}). {message}");}}
}
