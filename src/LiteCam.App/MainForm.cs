using LiteCam.Core;
using System.Diagnostics;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
namespace LiteCam.App;
internal sealed class MainForm:Form {
 readonly AppSettings settings;readonly SettingsStore store;readonly ModeController controller=new();
 readonly ComboBox mode=Choice("Virtual Camera","VRChat OSC"),kind=Choice("Video file","Camera device","VDO.Ninja","Phone video"),profile=Choice("640 × 480 · low load","1280 × 720 · HD","1920 × 1080 · Full HD","3840 × 2160 · 4K · heavy"),fps=Choice("60 FPS","30 FPS","15 FPS"),rotation=Choice("0°","90°","180°","270°");
 readonly TextBox source=new(){Dock=DockStyle.Fill},phone=new(){Dock=DockStyle.Fill},destination=new(){Dock=DockStyle.Fill};
 readonly NumericUpDown listenPort=new(){Minimum=1,Maximum=65535,Value=49983,Width=110},destinationPort=new(){Minimum=1,Maximum=65535,Value=9000,Width=110};
 readonly CheckBox loop=new(){Text="Loop video",AutoSize=true},mirror=new(){Text="Mirror output",AutoSize=true},preview=new(){Text="Preview (uses more resources)",AutoSize=true};
 readonly Button start=new(){Text="Start camera",AutoSize=true,BackColor=Color.FromArgb(22,112,92),ForeColor=Color.White,FlatStyle=FlatStyle.Flat,Padding=new Padding(14,5,14,5)},browse=new(){Text="Browse…",AutoSize=true};
 readonly Label status=new(){Text="Stopped · choose a source to begin",AutoSize=true,MaximumSize=new Size(580,0)},metrics=new(){AutoSize=true,ForeColor=Color.DimGray},hint=new(){AutoSize=true,MaximumSize=new Size(580,0)};
 readonly TableLayoutPanel cameraPanel=Grid(),oscPanel=Grid();
 readonly Button installButton=new(){Text="Install camera",AutoSize=true,Padding=new Padding(5,3,5,3)},removeButton=new(){Text="Remove camera",AutoSize=true,Padding=new Padding(5,3,5,3)},setupLogButton=new(){Text="Setup log",AutoSize=true,Padding=new Padding(5,3,5,3)},updateButton=new(){Text="Check updates",AutoSize=true,Padding=new Padding(5,3,5,3)};
 readonly Label cameraState=new(){AutoSize=true,Margin=new Padding(4,8,10,4),ForeColor=Color.DimGray};
 Label? linkLabel;
 static readonly string? BundledSourceHash=HashFile(Path.Combine(AppContext.BaseDirectory,"LiteCamSource.dll"));
 static string? HashFile(string? path){try{return string.IsNullOrEmpty(path)||!File.Exists(path)?null:Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));}catch{return null;}}
 const long FrameFileBytes=66355264;
 readonly TableLayoutPanel sourceHost=new(){Dock=DockStyle.Top,ColumnCount=1,RowCount=1,AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,Margin=Padding.Empty};
 readonly PictureBox picture=new(){Size=new Size(320,180),SizeMode=PictureBoxSizeMode.Zoom,BackColor=Color.FromArgb(25,28,30),Visible=false};
 readonly System.Windows.Forms.Timer timer=new(){Interval=200};readonly NotifyIcon tray=new(){Icon=SystemIcons.Application,Text="LiteCam"};
 CameraSession? camera;OscSession? osc;bool loading=true,busy,allowClose,pendingModeChange,cameraReady,updateBusy;GitHubUpdate? availableUpdate;string? appliedKey;Bitmap? frame;IntPtr pixels;DateTime lastMetric=DateTime.UtcNow;TimeSpan lastCpu=Process.GetCurrentProcess().TotalProcessorTime;
 public MainForm(SettingsStore store){
  this.store=store;settings=store.Load(out var warning);profile.Width=180;
  Text="LiteCam";Font=new Font("Segoe UI",9);BackColor=Color.FromArgb(248,249,250);ForeColor=Color.FromArgb(30,35,38);ClientSize=new Size(640,410);MinimumSize=new Size(580,380);StartPosition=FormStartPosition.CenterScreen;
  var root=new TableLayoutPanel {Dock=DockStyle.Fill,AutoScroll=true,Padding=new Padding(12),ColumnCount=1,RowCount=8};root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));Controls.Add(root);
  for(int i=0;i<8;i++)root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
  root.Controls.Add(new Label{Text="LiteCam",Font=new Font("Segoe UI",20,FontStyle.Bold),AutoSize=true});
  var output=Grid();AddRow(output,"Output",mode);root.Controls.Add(output);
  AddRow(cameraPanel,"Source",kind);var sourceRow=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=2,AutoSize=true};sourceRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));sourceRow.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));sourceRow.Controls.Add(source);sourceRow.Controls.Add(browse);linkLabel=AddRow(cameraPanel,"File / receiver link",sourceRow);
  var sizes=Flow(profile,fps,rotation);sizes.WrapContents=false;AddRow(cameraPanel,"Output format",sizes);var options=Flow(loop,mirror,preview);options.WrapContents=false;AddRow(cameraPanel,"Options",options);
  AddRow(oscPanel,"iPhone IP",phone);AddRow(oscPanel,"Receive port",listenPort);AddRow(oscPanel,"VRChat IP",destination);AddRow(oscPanel,"OSC port",destinationPort);
  var calibrate=Button("Calibrate neutral",()=>{if(osc==null){status.Text="Start OSC and wait for the phone before calibrating.";return;}osc.Calibrate();Save();status.Text="Neutral expression saved. Relax your face when calibrating.";});
  var reset=Button("Reset calibration",()=>{settings.Neutral=new float[102];Save();status.Text="Calibration reset.";});AddRow(oscPanel,"Expression baseline",Flow(calibrate,reset));
  sourceHost.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));sourceHost.RowStyles.Add(new RowStyle(SizeType.AutoSize));
  sourceHost.Controls.Add(cameraPanel,0,0);root.Controls.Add(sourceHost);
  root.Controls.Add(hint);root.Controls.Add(Flow(start,Button("Minimize to tray",()=>{tray.Visible=true;Hide();}),Button("Phone setup",ShowHelp),updateButton));
  installButton.Click+=async(_,_)=>await Install(false);removeButton.Click+=async(_,_)=>await Install(true);setupLogButton.Click+=(_,_)=>OpenSetupLog();updateButton.Click+=async(_,_)=>await CheckUpdatesAsync(false);
  root.Controls.Add(Flow(installButton,removeButton,setupLogButton,cameraState));
  var bottom=new FlowLayoutPanel{AutoSize=true,FlowDirection=FlowDirection.TopDown,WrapContents=false,Dock=DockStyle.Fill,Margin=new Padding(0,8,0,0)};bottom.Controls.Add(status);bottom.Controls.Add(metrics);bottom.Controls.Add(picture);root.Controls.Add(bottom);
  mode.SelectedIndex=(int)settings.Mode;kind.SelectedItem=settings.SourceKind;source.Text=settings.SourceKind=="Camera device"?settings.CameraDeviceName:settings.Source;profile.SelectedIndex=settings.Width switch{3840=>3,1920=>2,1280=>1,_=>0};fps.SelectedIndex=settings.Fps switch{60=>0,15=>2,_=>1};rotation.SelectedIndex=settings.Rotation/90;loop.Checked=settings.Loop;mirror.Checked=settings.Mirror;preview.Checked=settings.Preview;phone.Text=settings.PhoneAddress;listenPort.Value=settings.ListenPort;destination.Text=settings.DestinationAddress;destinationPort.Value=settings.DestinationPort;
  mode.SelectedIndexChanged+=async(_,_)=>{if(loading)return;ReadControls();Save();ShowMode();if(busy){pendingModeChange=true;return;}if(controller.IsRunning)await Apply(true);else if(settings.Mode==OutputMode.Camera)_=EnsureCameraAsync();else _=Task.Run(()=>NativeCamera.LC_ShutdownCamera());};
  kind.SelectedIndexChanged+=async(_,_)=>{if(loading)return;RememberSource();settings.SourceKind=kind.Text;source.Text=kind.Text=="Video file"?settings.VideoPath:kind.Text=="Camera device"?settings.CameraDeviceName:settings.ReceiverUrl;ReadControls();Save();ShowMode();await RestartIfChanged();};
 browse.Click+=async(_,_)=>{if(kind.Text=="Camera device"){var pick=await PickCameraAsync();if(pick!=null){settings.CameraDeviceId=pick.Id;settings.CameraDeviceName=pick.Name;source.Text=pick.Name;ReadControls();Save();await RestartIfChanged();}return;}using var file=new OpenFileDialog{Filter="Video files|*.mp4;*.mov;*.m4v;*.wmv;*.avi;*.mkv;*.webm|All files|*.*"};if(file.ShowDialog(this)==DialogResult.OK){source.Text=file.FileName;ReadControls();Save();await RestartIfChanged();}};
  source.Leave+=async(_,_)=>{ReadControls();Save();await RestartIfChanged();};phone.Leave+=async(_,_)=>{ReadControls();Save();await RestartIfChanged();};destination.Leave+=async(_,_)=>{ReadControls();Save();await RestartIfChanged();};
  foreach(var check in new[]{loop,mirror})check.CheckedChanged+=async(_,_)=>{if(!loading){ReadControls();Save();await RestartIfChanged();}};
  preview.CheckedChanged+=(_,_)=>{if(!loading){ReadControls();Save();}};
  foreach(var box in new[]{profile,fps,rotation})box.SelectedIndexChanged+=async(_,_)=>{if(!loading){ReadControls();Save();await RestartIfChanged();}};
  profile.SelectedIndexChanged+=(_,_)=>{if(!loading&&profile.SelectedIndex==3)status.Text="4K output selected: heavy on CPU and memory. Use 1080p or lower if the camera stutters.";};
  listenPort.ValueChanged+=async(_,_)=>{if(!loading){ReadControls();Save();await RestartIfChanged();}};destinationPort.ValueChanged+=async(_,_)=>{if(!loading){ReadControls();Save();await RestartIfChanged();}};
  start.Click+=async(_,_)=>await Apply(!controller.IsRunning);
  tray.DoubleClick+=(_,_)=>Restore();var menu=new ContextMenuStrip();menu.Items.Add("Open LiteCam",null,(_,_)=>Restore());menu.Items.Add("Check for updates",null,(_,_)=>_ = CheckUpdatesAsync(false));menu.Items.Add("Exit",null,(_,_)=>Close());tray.ContextMenuStrip=menu;
  timer.Tick+=(_,_)=>TickStatus();timer.Start();FormClosing+=ClosingAsync;loading=false;ShowMode();if(warning!=null)status.Text=warning;RefreshCameraState();if(cameraReady&&mode.SelectedIndex==0)_=EnsureCameraAsync();if(!Environment.GetCommandLineArgs().Contains("--ui-smoke"))Shown+=(_,_)=>_ = CheckUpdatesAsync(true);
 }
 static ComboBox Choice(params string[] values){var c=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=140};c.Items.AddRange(values);c.SelectedIndex=0;return c;}
 static TableLayoutPanel Grid(){var g=new TableLayoutPanel{AutoSize=true,Dock=DockStyle.Top,ColumnCount=2,Margin=new Padding(0,1,0,3)};g.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,118));g.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));return g;}
 static FlowLayoutPanel Flow(params Control[] controls){var f=new FlowLayoutPanel{AutoSize=true,Dock=DockStyle.Fill,WrapContents=true,Margin=Padding.Empty};foreach(var c in controls){c.Margin=new Padding(0,2,6,3);f.Controls.Add(c);}return f;}
 static Label AddRow(TableLayoutPanel panel,string title,Control control){int row=panel.RowCount++;panel.RowStyles.Add(new RowStyle(SizeType.AutoSize));var label=new Label{Text=title,AutoSize=true,Margin=new Padding(0,5,6,4)};panel.Controls.Add(label,0,row);panel.Controls.Add(control,1,row);return label;}
 static Button Button(string text,Action action){var b=new Button{Text=text,AutoSize=true,Padding=new Padding(5,3,5,3)};b.Click+=(_,_)=>action();return b;}
 void RememberSource(){if(settings.SourceKind=="Video file")settings.VideoPath=source.Text.Trim();else if(settings.SourceKind=="Camera device")settings.CameraDeviceName=source.Text.Trim();else settings.ReceiverUrl=source.Text.Trim();}
 void ReadControls(){if(loading)return;settings.Mode=(OutputMode)mode.SelectedIndex;settings.SourceKind=kind.Text;settings.Source=source.Text.Trim();RememberSource();settings.Width=profile.SelectedIndex==3?3840:profile.SelectedIndex==2?1920:profile.SelectedIndex==1?1280:640;settings.Height=profile.SelectedIndex==3?2160:profile.SelectedIndex==2?1080:profile.SelectedIndex==1?720:480;settings.Fps=fps.SelectedIndex switch{0=>60,2=>15,_=>30};settings.Rotation=rotation.SelectedIndex*90;settings.Loop=loop.Checked;settings.Mirror=mirror.Checked;settings.Preview=preview.Checked;settings.PhoneAddress=phone.Text.Trim();settings.ListenPort=(int)listenPort.Value;settings.DestinationAddress=destination.Text.Trim();settings.DestinationPort=(int)destinationPort.Value;}
 void Save(){try{store.Save(settings);}catch(Exception e)when(e is IOException or UnauthorizedAccessException){status.Text="Could not save settings: "+e.Message;}}
 void ShowMode(){
  bool isCamera=mode.SelectedIndex==0;cameraPanel.Visible=isCamera;oscPanel.Visible=!isCamera;
  var active=isCamera?(Control)cameraPanel:oscPanel;if(sourceHost.Controls.Count==0||sourceHost.Controls[0]!=active){sourceHost.Controls.Clear();sourceHost.Controls.Add(active,0,0);}
  if(linkLabel!=null)linkLabel.Text=kind.Text=="Camera device"?"Camera device":"File / receiver link";
  source.ReadOnly=kind.Text=="Camera device";browse.Text=kind.Text=="Camera device"?"Select camera…":"Browse…";
  browse.Enabled=!busy&&(kind.Text is "Video file" or "Camera device");
  hint.Text=isCamera?(kind.Text=="Camera device"?"Pick a Windows camera or capture card. Source changes apply live; format changes after Stop/Start.":"Choose LiteCam in Discord. Source changes apply live; format changes after Stop/Start. Phone/VDO uses a receiver link."):"Open iFacialMocap and point it at this PC. Enable OSC and native face tracking in VRChat. Whole face visible.";
  start.Text=controller.IsRunning?"Stop":isCamera?"Start camera":"Start OSC";
 }
 async Task Apply(bool run){
  if(busy)return;busy=true;mode.Enabled=false;start.Enabled=false;SetSourceConfig(false);SetFormatConfig(false);browse.Enabled=false;ReadControls();Save();status.Text=run?"Starting…":"Stopping…";
  try{
   await controller.StopAsync();camera=null;osc=null;ClearPreview();
   if(run){if(settings.Mode==OutputMode.Camera){camera=new CameraSession(Clone());await controller.SwitchAsync(camera);}else{try{await Task.Run(()=>NativeCamera.LC_ShutdownCamera());}catch{}osc=new OscSession(settings);await controller.SwitchAsync(osc);}}
   status.Text=run?"Started":"Stopped";if(run)MarkApplied();else appliedKey=null;
  }catch(Exception e){camera=null;osc=null;appliedKey=null;status.Text=e.Message;}
  finally{busy=false;mode.Enabled=true;start.Enabled=true;SetSourceConfig(true);SetFormatConfig(!controller.IsRunning);ShowMode();browse.Enabled=kind.Text is "Video file" or "Camera device";if(pendingModeChange){pendingModeChange=false;if(controller.IsRunning){try{BeginInvoke(new Action(async()=>await Apply(true)));}catch(ObjectDisposedException){}}}}
 }
 AppSettings Clone()=>System.Text.Json.JsonSerializer.Deserialize<AppSettings>(System.Text.Json.JsonSerializer.Serialize(settings))!;
 void SetSourceConfig(bool enabled){foreach(Control control in new Control[]{kind,source})control.Enabled=enabled;}
 void SetFormatConfig(bool enabled){foreach(Control control in new Control[]{profile,fps,rotation,loop,mirror,phone,listenPort,destination,destinationPort})control.Enabled=enabled;}
 void Restore(){Show();WindowState=FormWindowState.Normal;Activate();tray.Visible=false;}
 void TickStatus(){
  if(!busy){if(camera!=null&&controller.IsRunning)status.Text=camera.Status;if(osc!=null&&controller.IsRunning)status.Text=osc.Status;}
  var now=DateTime.UtcNow;if((now-lastMetric).TotalSeconds>=1){using var p=Process.GetCurrentProcess();double cpu=(p.TotalProcessorTime-lastCpu).TotalSeconds/(now-lastMetric).TotalSeconds/Environment.ProcessorCount*100;lastCpu=p.TotalProcessorTime;lastMetric=now;RefreshCameraState();metrics.Text=$"App CPU {cpu:F1}%   ·   App memory {p.WorkingSet64/1048576d:F0} MB   ·   Camera host/browser usage is additional";}
  picture.Visible=preview.Checked&&mode.SelectedIndex==0&&controller.IsRunning;
  if(!picture.Visible||!Visible||WindowState==FormWindowState.Minimized||camera==null)return;
  int width=settings.Width,height=settings.Height;
  if(frame==null||frame.Width!=width||frame.Height!=height){ClearPreview();frame=new Bitmap(width,height,PixelFormat.Format32bppRgb);pixels=Marshal.AllocHGlobal(width*height*4);picture.Image=frame;}
  if(NativeCamera.LC_CopyLatest(pixels,width*height*4)>=0){var data=frame.LockBits(new Rectangle(0,0,width,height),ImageLockMode.WriteOnly,PixelFormat.Format32bppRgb);try{unsafe{Buffer.MemoryCopy((void*)pixels,(void*)data.Scan0,width*height*4,width*height*4);}}finally{frame.UnlockBits(data);}picture.Invalidate();}
 }
 void ClearPreview(){picture.Image=null;frame?.Dispose();frame=null;if(pixels!=IntPtr.Zero){Marshal.FreeHGlobal(pixels);pixels=IntPtr.Zero;}}
 async Task Install(bool remove){
  string action=remove?"Remove camera":"Install camera";
  if(busy||controller.IsRunning){status.Text="Stop output before installing or removing the camera.";return;}
  string script=Path.Combine(AppContext.BaseDirectory,"scripts",remove?"remove-camera.ps1":"install-camera.ps1");
  if(!File.Exists(script)){status.Text="Use the packaged build; camera setup scripts are missing here.";return;}
  busy=true;installButton.Enabled=false;removeButton.Enabled=false;
  bool installed=false;
  try{
   try{await Task.Run(()=>NativeCamera.LC_ShutdownCamera());}catch{}
   string sid=System.Security.Principal.WindowsIdentity.GetCurrent().User?.Value??"";
   string arguments="-NoProfile -ExecutionPolicy Bypass -File \""+script+"\"";
   if(!remove&&sid.Length>0)arguments+=" -UserSid \""+sid+"\"";
   var info=new ProcessStartInfo("powershell.exe"){UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden,Arguments=arguments};
   using var p=Process.Start(info)!;
   await p.WaitForExitAsync();
   int code=p.ExitCode;
   if(remove){
    if(code==0)status.Text="Camera removed. Other cameras were not changed.";
    else if(code==2)status.Text="Camera was unregistered, but some files are still in use. Close Discord/camera apps, then press Remove camera again to clean up.";
    else ShowSetupLog("Remove camera failed (exit "+code+")");
   }else{
    if(code==0){status.Text="Camera installed. Start a source, then select LiteCam in Discord; restart Discord if it does not appear.";installed=true;}
    else ShowSetupLog("Install camera failed (exit "+code+")");
   }
  }catch(Exception e){status.Text=action+": "+e.Message;}
  finally{busy=false;RefreshCameraState();}
  if(!remove&&installed&&cameraReady)await EnsureCameraAsync();
 }
 static string SetupLogPath()=>Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData),"LiteCam-setup.log");
 static string? ReadSetupLogTail(){try{var lines=File.ReadAllLines(SetupLogPath());return lines.Length==0?"(empty setup log)":string.Join(Environment.NewLine,lines.Skip(Math.Max(0,lines.Length-14)));}catch{return null;}}
 void OpenSetupLog(){string path=SetupLogPath();if(!File.Exists(path)){status.Text="No camera setup log has been written yet.";return;}try{Process.Start(new ProcessStartInfo("notepad.exe","\""+path+"\""){UseShellExecute=true});}catch(Exception e){status.Text="Could not open setup log: "+e.Message;}}
 void ShowSetupLog(string title){string path=SetupLogPath();string text=ReadSetupLogTail()??("Could not read the setup log at "+path+".");MessageBox.Show(this,text+Environment.NewLine+Environment.NewLine+"Log: "+path,title,MessageBoxButtons.OK,MessageBoxIcon.Error);status.Text=title+". Click Setup log for details.";}
 void RefreshCameraState(){
  const string clsidPath=@"SOFTWARE\Classes\CLSID\{595169C8-9647-47DA-A2DF-1379FDAF8347}";
  string? dll=null;try{using var key=Microsoft.Win32.Registry.LocalMachine.OpenSubKey(clsidPath+@"\InprocServer32");dll=key?.GetValue(null) as string;}catch{}
  string data=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData),"LiteCam");
  bool files=Directory.Exists(data);bool keyOk=!string.IsNullOrWhiteSpace(dll)&&File.Exists(dll);
  long frames=0;try{var info=new FileInfo(Path.Combine(data,"frames.bin"));if(info.Exists)frames=info.Length;}catch{}
  bool framesOk=frames==FrameFileBytes;bool sourceOk=keyOk&&BundledSourceHash!=null&&HashFile(dll)==BundledSourceHash;cameraReady=keyOk&&framesOk&&sourceOk;
  if(controller.IsRunning){cameraState.Text="Camera: installed · output running";cameraState.ForeColor=Color.SeaGreen;}
  else if(keyOk&&framesOk&&sourceOk){cameraState.Text="Camera: installed";cameraState.ForeColor=Color.SeaGreen;}
  else if(keyOk){cameraState.Text="Camera: installed · needs repair";cameraState.ForeColor=Color.DarkOrange;}
  else if(files){cameraState.Text="Camera: not registered · files remain";cameraState.ForeColor=Color.DarkOrange;}
  else{cameraState.Text="Camera: not installed";cameraState.ForeColor=Color.DimGray;}
  installButton.Text=keyOk||files?"Repair camera":"Install camera";
  installButton.Enabled=!busy&&!controller.IsRunning;
  removeButton.Enabled=!busy&&!controller.IsRunning&&(keyOk||files);
 }
 async Task EnsureCameraAsync(){if(!cameraReady)return;try{await Task.Run(()=>NativeCamera.Check(NativeCamera.LC_EnsureCamera(),"Creating virtual camera"));}catch(Exception e){if(!controller.IsRunning)status.Text="Camera device: "+e.Message;}}
 string ConfigKey()=>string.Join("|",settings.Mode,settings.SourceKind,settings.Source,settings.CameraDeviceId,settings.Width,settings.Height,settings.Fps,settings.Rotation,settings.Mirror,settings.Loop,settings.PhoneAddress,settings.ListenPort,settings.DestinationAddress,settings.DestinationPort);
 void MarkApplied()=>appliedKey=ConfigKey();
 async Task RestartIfChanged(){if(loading||busy||!controller.IsRunning)return;if(appliedKey==ConfigKey())return;await Apply(true);}
 async Task CheckUpdatesAsync(bool silent){
  if(updateBusy)return;
  updateBusy=true;updateButton.Enabled=false;
  try{
   var update=availableUpdate??await Updates.CheckAsync();
   if(update==null){availableUpdate=null;updateButton.Text="Check updates";if(!silent)status.Text=$"LiteCam {Updates.CurrentVersion} is up to date.";return;}
   availableUpdate=update;updateButton.Text="Update "+update.Version.ToString(3);
   if(silent)return;
   if(MessageBox.Show(this,$"LiteCam {update.Version} is available (current {Updates.CurrentVersion}).\n\nDownload and install now? LiteCam will close and restart.", "LiteCam update",MessageBoxButtons.YesNo,MessageBoxIcon.Information)!=DialogResult.Yes)return;
   status.Text="Downloading update…";var source=await Updates.DownloadAsync(update);
   status.Text="Installing update…";Updates.Apply(source);
   status.Text="Updating; LiteCam will restart.";Close();
  }catch(Exception e){availableUpdate=null;updateButton.Text="Check updates";if(!silent)status.Text="Update: "+e.Message;}
  finally{updateBusy=false;if(!IsDisposed)updateButton.Enabled=true;}
 }

 async Task<CameraDevice?> PickCameraAsync(){
  CameraDevice[] devices;
  try{devices=await Task.Run(()=>NativeCamera.Devices());}catch(Exception e){status.Text="Camera enumeration failed: "+e.Message;return null;}
  devices=devices.Where(d=>!d.Name.StartsWith("LiteCam",StringComparison.OrdinalIgnoreCase)).ToArray();
  if(devices.Length==0){MessageBox.Show(this,"No camera or capture devices found. Connect a UVC/DirectShow device that Windows can enumerate. Cameras with no Windows driver will not appear.","Select camera",MessageBoxButtons.OK,MessageBoxIcon.Information);return null;}
  using var dialog=new Form{Text="Select camera device",FormBorderStyle=FormBorderStyle.FixedDialog,StartPosition=FormStartPosition.CenterParent,ClientSize=new Size(560,360),MinimizeBox=false,MaximizeBox=false,ShowInTaskbar=false,ShowIcon=false};
  var list=new ListBox{Dock=DockStyle.Fill,IntegralHeight=false};
  foreach(var device in devices)list.Items.Add(device.Name);
  int selected=Array.FindIndex(devices,d=>d.Id==settings.CameraDeviceId);if(selected>=0)list.SelectedIndex=selected;else if(list.Items.Count>0)list.SelectedIndex=0;
  Button ok=new(){Text="OK",DialogResult=DialogResult.OK,AutoSize=true},cancel=new(){Text="Cancel",DialogResult=DialogResult.Cancel,AutoSize=true};
  var buttons=new FlowLayoutPanel{Dock=DockStyle.Bottom,FlowDirection=FlowDirection.RightToLeft,AutoSize=true,Padding=new Padding(0,8,0,0)};buttons.Controls.Add(cancel);buttons.Controls.Add(ok);
  dialog.Controls.Add(list);dialog.Controls.Add(buttons);dialog.AcceptButton=ok;dialog.CancelButton=cancel;
  return dialog.ShowDialog(this)==DialogResult.OK&&list.SelectedIndex>=0?devices[list.SelectedIndex]:null;
 }
 void ShowHelp()=>MessageBox.Show(this,"CAMERA MODE\nSelect a file, open VDO.Ninja on your phone and paste its receiver/view link, or choose Camera device and pick a Windows camera/capture card. Camera device mode replaces OBS for devices Windows can enumerate; cameras with no Windows driver will not appear. Start LiteCam and select it in Discord or another camera app.\n\nOSC MODE\nInstall iFacialMocap on an iPhone with TrueDepth. Use the same reachable Wi-Fi network. Enter the phone's IP here, and set the phone app's destination to this PC, port 49983. Allow local-network access. Enable OSC in VRChat and use an avatar with Face Tracking / Use All Tracking Keys.\n\nPC addresses: "+string.Join(", ",System.Net.Dns.GetHostAddresses(System.Net.Dns.GetHostName()).Where(a=>a.AddressFamily==System.Net.Sockets.AddressFamily.InterNetwork))+"\n\nSwitching output stops the previous pipeline. You may also need to switch phone apps. A VR headset covering your face prevents this iPhone tracking method. No video-to-expression inference runs on your PC.","Phone setup",MessageBoxButtons.OK,MessageBoxIcon.Information);
 async void ClosingAsync(object? sender,FormClosingEventArgs e){if(allowClose)return;e.Cancel=true;if(busy)return;busy=true;timer.Stop();try{await controller.StopAsync();}catch{}try{await Task.Run(()=>NativeCamera.LC_ShutdownCamera());}catch{}ReadControls();Save();ClearPreview();tray.Visible=false;tray.Dispose();timer.Dispose();allowClose=true;Close();}
}
