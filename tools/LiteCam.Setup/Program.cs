using System.Diagnostics;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;

namespace LiteCam.Setup;

internal static class Program {
 const string ResourceName="LiteCam.Payload.zip";
 [STAThread]static int Main(){
  try{
   if(Process.GetProcessesByName("LiteCam").Length>0){
    Info("LiteCam is running.\n\nRight-click the LiteCam tray icon, choose Exit, then run Setup again.");
    return 1;
   }
   string programs=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Programs");
   string install=Path.Combine(programs,"LiteCam");
   string staging=Path.Combine(programs,".LiteCam-setup-"+Guid.NewGuid().ToString("N"));
   Directory.CreateDirectory(staging);
   try{
    using var payload=Assembly.GetExecutingAssembly().GetManifestResourceStream(ResourceName)
     ??throw new InvalidOperationException("The setup payload is missing.");
    using var zip=new ZipArchive(payload,ZipArchiveMode.Read);
    zip.ExtractToDirectory(staging);
    string source=Path.Combine(staging,"LiteCam");
    if(!File.Exists(Path.Combine(source,"LiteCam.exe")))
     throw new InvalidOperationException("The setup payload is invalid.");
    if(Directory.Exists(install))Directory.Delete(install,true);
    Directory.Move(source,install);
   }finally{
    try{if(Directory.Exists(staging))Directory.Delete(staging,true);}catch{}
   }
   string exe=Path.Combine(install,"LiteCam.exe");
   Process.Start(new ProcessStartInfo(exe){WorkingDirectory=install,UseShellExecute=true});
   return 0;
  }catch(Exception e){
   Error("LiteCam could not be installed.\n\n"+e.Message);
   return 1;
  }
 }
 [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern int MessageBox(IntPtr h,string text,string caption,uint type);
 static void Info(string text)=>MessageBox(IntPtr.Zero,text,"LiteCam Setup",0x40);
 static void Error(string text)=>MessageBox(IntPtr.Zero,text,"LiteCam Setup",0x10);
}
