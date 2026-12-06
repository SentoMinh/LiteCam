using System.Runtime.InteropServices;
namespace LiteCam.App;
internal static class NativeCamera {
 const string Dll="LiteCamBridge.dll";
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Open(int width,int height,int fps);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Publish(IntPtr pixels,int width,int height,int stride,int rgba,int rotation,int mirror);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode)]internal static extern int LC_Play(string path,int loop,int rotation,int mirror);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_StopPlayer();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Close();
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_CopyLatest(IntPtr destination,int capacity);
 [DllImport(Dll,CallingConvention=CallingConvention.Cdecl)]internal static extern int LC_Status(out long frames,out int playerState);
 internal static void Check(int hr,string action){if(hr<0)throw new InvalidOperationException($"{action} failed (0x{hr:X8}). {Marshal.GetExceptionForHR(hr)?.Message}");}
}
