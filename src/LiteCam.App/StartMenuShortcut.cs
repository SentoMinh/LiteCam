namespace LiteCam.App;
internal static class StartMenuShortcut {
 internal static void Ensure(){
  try{
   string programs=Environment.GetFolderPath(Environment.SpecialFolder.Programs);
   string exe=Environment.ProcessPath??Path.Combine(AppContext.BaseDirectory,"LiteCam.exe");
   if(string.IsNullOrWhiteSpace(programs)||!File.Exists(exe))return;
   string link=Path.Combine(programs,"LiteCam.lnk");
   var shellType=Type.GetTypeFromProgID("WScript.Shell");
   if(shellType==null)return;
   dynamic shell=Activator.CreateInstance(shellType)!;
   if(File.Exists(link)){
    try{
     dynamic existing=shell.CreateShortcut(link);
     string target=(string)existing.TargetPath;
     if(string.Equals(Path.GetFullPath(target),Path.GetFullPath(exe),StringComparison.OrdinalIgnoreCase))return;
    }catch{}
   }
   dynamic shortcut=shell.CreateShortcut(link);
   shortcut.TargetPath=exe;
   shortcut.WorkingDirectory=AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar);
   shortcut.IconLocation=exe+",0";
   shortcut.Description="LiteCam virtual camera and OSC";
   shortcut.WindowStyle=1;
   shortcut.Save();
  }catch{}
 }
}
