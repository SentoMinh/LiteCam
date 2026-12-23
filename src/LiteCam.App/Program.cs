using LiteCam.Core;
namespace LiteCam.App;
internal static class Program {
 [STAThread]static void Main(string[] args){
  ApplicationConfiguration.Initialize();
  if(args.Contains("--browser-smoke")){Smoke.RunBrowser(args);return;}
  if(args.Contains("--vdo-smoke")){VdoSmoke.Run();return;}
  if(args.Contains("--native-smoke")){NativeSmoke.Run(args);return;}
  if(args.Contains("--check-updates")){
   Directory.CreateDirectory("artifacts");
   try{
    var update=Updates.CheckAsync().GetAwaiter().GetResult();
    File.WriteAllText(Path.Combine("artifacts","update-check.json"),update==null?System.Text.Json.JsonSerializer.Serialize(new{current=Updates.CurrentVersion.ToString(3),update=(string?)null}):System.Text.Json.JsonSerializer.Serialize(new{current=Updates.CurrentVersion.ToString(3),tag=update.Tag,version=update.Version.ToString(3),asset=update.AssetUrl,sha=update.ShaUrl},new System.Text.Json.JsonSerializerOptions{WriteIndented=true}));
    Environment.ExitCode=0;
   }catch(Exception e){File.WriteAllText(Path.Combine("artifacts","update-check.json"),System.Text.Json.JsonSerializer.Serialize(new{error=e.Message},new System.Text.Json.JsonSerializerOptions{WriteIndented=true}));Environment.ExitCode=1;}
   return;
  }
  if(args.Contains("--update-download")){
   Directory.CreateDirectory("artifacts");
   try{
    var update=Updates.CheckAsync().GetAwaiter().GetResult()??throw new Exception("No update available.");
    string root=Updates.DownloadAsync(update).GetAwaiter().GetResult();
    File.WriteAllText(Path.Combine("artifacts","update-download.json"),System.Text.Json.JsonSerializer.Serialize(new{tag=update.Tag,version=update.Version.ToString(3),root},new System.Text.Json.JsonSerializerOptions{WriteIndented=true}));
    Environment.ExitCode=0;
   }catch(Exception e){File.WriteAllText(Path.Combine("artifacts","update-download.json"),System.Text.Json.JsonSerializer.Serialize(new{error=e.Message},new System.Text.Json.JsonSerializerOptions{WriteIndented=true}));Environment.ExitCode=1;}
   return;
  }
  var path=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LiteCam","settings.json");
  bool smoke=args.Contains("--ui-smoke");if(smoke){path=Path.Combine(Path.GetTempPath(),"LiteCam-ui-smoke.json");Environment.SetEnvironmentVariable("LITECAM_NO_VCAM","1");}
  using var single=new Mutex(true,"Local\\LiteCam.Desktop.v1",out bool first);if(!first&&!smoke){MessageBox.Show("LiteCam is already running. Check the system tray.");return;}
  if(!smoke){
   Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
   Application.ThreadException+=(_,e)=>{IssueReporter.OpenAuto("Unexpected UI error",e.Exception,null);MessageBox.Show("LiteCam hit an unexpected error. A pre-filled GitHub issue was opened in your browser so you can review and report it.\n\n"+e.Exception.Message,"LiteCam error",MessageBoxButtons.OK,MessageBoxIcon.Error);};
   AppDomain.CurrentDomain.UnhandledException+=(_,e)=>{if(e.ExceptionObject is Exception error)IssueReporter.OpenAuto("Unexpected error",error,null);};
  }
  using var form=new MainForm(new SettingsStore(path));
  if(!smoke)StartMenuShortcut.Ensure();
  if(smoke){form.ShowInTaskbar=false;form.StartPosition=FormStartPosition.Manual;form.Location=new Point(-30000,-30000);form.Shown+=(_,_)=>{Directory.CreateDirectory("artifacts");using var bitmap=new Bitmap(form.Width,form.Height);form.DrawToBitmap(bitmap,new Rectangle(Point.Empty,bitmap.Size));bitmap.Save("artifacts/ui.png");form.Close();};}
  Application.Run(form);
 }
}
