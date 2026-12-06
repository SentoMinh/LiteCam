using System.Runtime.InteropServices;
namespace LiteCam.App;
internal static class NativeCamera {
 const string Dll="LiteCamBridge.dll";
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Open(int width,int height,int fps);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Publish(IntPtr pixels,int width,int height,int stride,int rgba,int rotation,int mirror);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode)]internal static extern int LC_Play(string path,int loop,int rotation,int mirror);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_EnsureCamera();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_ShutdownCamera();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_StopPlayer();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Close();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_CopyLatest(IntPtr destination,int capacity);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Status(out long frames,out int playerState);
 internal static void Check(int hr,string action){if(hr<0){string message=Marshal.GetExceptionForHR(hr)?.Message??"Unknown error";if(hr==unchecked((int)0x80070002))message+=" The camera is not installed; use Install camera.";if(hr==unchecked((int)0x80070005))message+=" Allow camera access in Windows Settings > Privacy & security > Camera, or run Install/Repair camera again.";if(hr==unchecked((int)0x8007007A))message+=" The camera data file is out of date; run Repair camera.";if(hr==unchecked((int)0x80070020))message+=" Close apps using the LiteCam camera and retry.";throw new InvalidOperationException($"{action} failed (0x{hr:X8}). {message}");}}
}
