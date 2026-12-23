using LiteCam.Core;
using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
namespace LiteCam.App;
// GitHub requires an authenticated user to create an issue, so the app opens a pre-filled
// new-issue page in the default browser. Nothing is sent until the user reviews and submits it.
internal static class IssueReporter {
 const string NewIssueUrl="https://github.com/SentoMinh/LiteCam/issues/new";
 static readonly object Gate=new();
 static readonly Dictionary<string,DateTime> AutoOpened=new(StringComparer.Ordinal);
 static int autoOpenCount;

 internal static bool OpenManual(AppSettings? settings,string? statusText=null,string? context=null){
  string title="LiteCam problem report"+(context==null?"":" — "+Clean(context,80));
  try{return Open(title,BuildBody(context??"Manual report",settings,statusText,null,true));}catch{return false;}
 }

 internal static bool OpenAuto(string context,Exception error,AppSettings? settings){
  try{
   if(!ShouldAutoReport(error))return false;
   string key=context+"|"+error.Message;
   lock(Gate){
    var now=DateTime.UtcNow;
    if(AutoOpened.TryGetValue(key,out var last)&&(now-last).TotalMinutes<5)return false;
    if(autoOpenCount>=4)return false;
    AutoOpened[key]=now;autoOpenCount++;
   }
   string title=("LiteCam error: "+context).Trim();
   return Open(title,BuildBody(context,settings,null,error,false));
  }catch{return false;}
 }

 internal static bool ShouldAutoReport(Exception e){
  if(e is OperationCanceledException or FileNotFoundException or DirectoryNotFoundException or ArgumentException or UpdateException)return false;
  if(e is Win32Exception w&&w.NativeErrorCode==1223)return false; // UAC cancelled by the user
  if(e is InvalidOperationException io){
   string message=io.Message??"";
   if(message.StartsWith("UDP port ",StringComparison.Ordinal)||message=="Select a camera device first.")return false;
  }
  return true;
 }

 static bool Open(string title,string body){
  try{
   if(title.Length>150)title=title[..150]+"…";
   string url=NewIssueUrl+"?title="+Uri.EscapeDataString(title)+"&body="+Uri.EscapeDataString(body);
   string? diagnosticFile=Environment.GetEnvironmentVariable("LITECAM_ISSUE_URL_FILE");
   if(!string.IsNullOrEmpty(diagnosticFile)){File.WriteAllText(diagnosticFile,url);return true;}
   Process.Start(new ProcessStartInfo(url){UseShellExecute=true});
   return true;
  }catch{return false;}
 }

 static string BuildBody(string context,AppSettings? settings,string? statusText,Exception? error,bool manual){
  var body=new StringBuilder();
  body.AppendLine("### What happened").AppendLine();
  if(manual)body.AppendLine("<!-- Describe what you were doing and what went wrong. -->");
  else body.AppendLine(Clean(context,200));
  if(error!=null){
   body.AppendLine().AppendLine("### Error").AppendLine().AppendLine("```");
   body.AppendLine(Clean(error.Message,700));
   body.AppendLine("```");
   string stack=Clean(error.StackTrace,700);
   if(stack.Length>0)body.AppendLine().AppendLine("<details><summary>Stack trace</summary>").AppendLine().AppendLine("```").AppendLine(stack).AppendLine("```").AppendLine("</details>");
  }
  body.AppendLine().AppendLine("### Environment").AppendLine();
  body.AppendLine($"- LiteCam {Updates.CurrentVersion}");
  body.AppendLine($"- OS: {RuntimeInformation.OSDescription}");
  body.AppendLine($"- Architecture: {RuntimeInformation.ProcessArchitecture}");
  if(settings!=null){
   body.AppendLine($"- Mode: {(settings.Mode==OutputMode.Camera?"Virtual Camera":"VRChat OSC")}");
   body.AppendLine($"- Source: {Clean(settings.SourceKind,40)}");
   body.AppendLine($"- Output: {settings.Width}×{settings.Height} @ {settings.Fps} FPS");
   body.AppendLine($"- Rotation: {settings.Rotation}°, Mirror: {(settings.Mirror?"yes":"no")}, Loop: {(settings.Loop?"yes":"no")}, Preview: {(settings.Preview?"yes":"no")}");
  }
  if(manual&&!string.IsNullOrWhiteSpace(statusText))body.AppendLine().AppendLine("### Last status").AppendLine().AppendLine("`"+Clean(statusText,300).Replace("`","'")+"`");
  body.AppendLine().AppendLine(manual?"<!-- Opened from LiteCam. Remove any private details before submitting. -->":"<!-- Opened automatically by LiteCam after an error. Review and remove any private details before submitting. -->");
  string text=body.ToString().Trim();
  if(text.Length>2300)text=text[..2300]+"\n…";
  return text;
 }

 static string Clean(string? value,int max){
  if(string.IsNullOrEmpty(value))return "";
  string text=Regex.Replace(value,@"https?://[^\s""'<>]+","[url hidden]");
  text=Regex.Replace(text,@"\bS-1-5-\d+(?:-\d+)+\b","S-1-5-…");
  text=Regex.Replace(text,@"(?i)\b[A-Z]:\\[^\s""'<>]+","<path>");
  text=text.Trim();
  if(text.Length>max)text=text[..max]+"…";
  return text;
 }
}
