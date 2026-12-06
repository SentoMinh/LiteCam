using LiteCam.Core;
namespace LiteCam.App;
internal static class Program {
 [STAThread]static void Main(string[] args){
  ApplicationConfiguration.Initialize();
  if(args.Contains("--browser-smoke")){Smoke.RunBrowser(args);return;}
  if(args.Contains("--vdo-smoke")){VdoSmoke.Run();return;}
  if(args.Contains("--native-smoke")){NativeSmoke.Run(args);return;}
  var path=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LiteCam","settings.json");
  bool smoke=args.Contains("--ui-smoke");if(smoke){path=Path.Combine(Path.GetTempPath(),"LiteCam-ui-smoke.json");Environment.SetEnvironmentVariable("LITECAM_NO_VCAM","1");}
  using var single=new Mutex(true,"Local\\LiteCam.Desktop.v1",out bool first);if(!first&&!smoke){MessageBox.Show("LiteCam is already running. Check the system tray.");return;}
  using var form=new MainForm(new SettingsStore(path));
  if(smoke){form.ShowInTaskbar=false;form.StartPosition=FormStartPosition.Manual;form.Location=new Point(-30000,-30000);form.Shown+=(_,_)=>{Directory.CreateDirectory("artifacts");using var bitmap=new Bitmap(form.Width,form.Height);form.DrawToBitmap(bitmap,new Rectangle(Point.Empty,bitmap.Size));bitmap.Save("artifacts/ui.png");form.Close();};}
  Application.Run(form);
 }
}
