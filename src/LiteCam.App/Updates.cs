using System.Diagnostics;
using System.IO.Compression;
using System.Net;
using System.Net.Http.Headers;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
namespace LiteCam.App;
internal sealed class UpdateException(string message) : Exception(message);
internal sealed record GitHubUpdate(string Tag, Version Version, string AssetUrl, string? ShaUrl, string Notes, string HtmlUrl);
internal static class Updates {
 const string Repository="SentoMinh/LiteCam";
 static readonly HttpClient Http=new(){Timeout=TimeSpan.FromMinutes(5)};
 static Updates(){Http.DefaultRequestHeaders.UserAgent.ParseAdd("LiteCam-Updater");}
 internal static Version CurrentVersion {
  get{
   var version=Assembly.GetEntryAssembly()?.GetName().Version??new Version(1,0,0);
   return new Version(version.Major,version.Minor,Math.Max(version.Build,0));
  }
 }
 static string? Token=>Environment.GetEnvironmentVariable("LITECAM_GITHUB_TOKEN");
 static void Authorize(HttpRequestMessage request){if(!string.IsNullOrEmpty(Token))request.Headers.Authorization=new AuthenticationHeaderValue("Bearer",Token);}
 internal static async Task<GitHubUpdate?> CheckAsync(CancellationToken token=default){
  string url=Environment.GetEnvironmentVariable("LITECAM_UPDATE_URL")??($"https://api.github.com/repos/{Repository}/releases/latest");
  using var request=new HttpRequestMessage(HttpMethod.Get,url);
  request.Headers.UserAgent.ParseAdd("LiteCam-Updater");
  request.Headers.Accept.ParseAdd("application/vnd.github+json");
  Authorize(request);
  using var response=await Http.SendAsync(request,HttpCompletionOption.ResponseHeadersRead,token);
  if(response.StatusCode==HttpStatusCode.NotFound)throw new UpdateException($"No GitHub release was found. The repository is private or has no published release. Set LITECAM_GITHUB_TOKEN for a private repository, or publish a public release.");
  if(response.StatusCode==HttpStatusCode.Unauthorized||response.StatusCode==HttpStatusCode.Forbidden)throw new UpdateException("GitHub denied the update request. The repository may be private; set LITECAM_GITHUB_TOKEN.");
  if(!response.IsSuccessStatusCode)throw new UpdateException($"GitHub update check failed ({(int)response.StatusCode} {response.ReasonPhrase}).");
  using var json=JsonDocument.Parse(await response.Content.ReadAsStringAsync(token));var root=json.RootElement;
  string tag=root.GetProperty("tag_name").GetString()??"";if(!Version.TryParse(tag.TrimStart('v','V'),out var version))throw new UpdateException("The latest GitHub release has no valid version tag.");
  if(version.Build<0)version=new Version(version.Major,version.Minor,0);
  string? assetUrl=null,shaUrl=null;
  foreach(var asset in root.GetProperty("assets").EnumerateArray()){
   string name=asset.GetProperty("name").GetString()??"";
   string assetHref=asset.GetProperty("browser_download_url").GetString()??"";
   if(name.Equals("LiteCam-win-x64.zip",StringComparison.OrdinalIgnoreCase))assetUrl=assetHref;
   if(name.Equals("LiteCam-win-x64.zip.sha256",StringComparison.OrdinalIgnoreCase))shaUrl=assetHref;
  }
  if(assetUrl==null)throw new UpdateException("The GitHub release does not contain LiteCam-win-x64.zip.");
  if(version<=CurrentVersion)return null;
  string notes=root.TryGetProperty("body",out var body)?body.GetString()??"":"";
  string html=root.TryGetProperty("html_url",out var htmlUrl)?htmlUrl.GetString()??"":"";
  return new GitHubUpdate(tag,version,assetUrl,shaUrl,notes,html);
 }
 internal static async Task<string> DownloadAsync(GitHubUpdate update,CancellationToken token=default){
  string folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LiteCam","updates",update.Version.ToString(3));
  if(Directory.Exists(folder))Directory.Delete(folder,true);
  Directory.CreateDirectory(folder);
  string zip=Path.Combine(folder,"LiteCam-win-x64.zip");
  using(var request=new HttpRequestMessage(HttpMethod.Get,update.AssetUrl)){
   Authorize(request);
   request.Headers.Accept.ParseAdd("application/octet-stream");
   using var response=await Http.SendAsync(request,HttpCompletionOption.ResponseHeadersRead,token);
   if(!response.IsSuccessStatusCode)throw new UpdateException($"Update download failed ({(int)response.StatusCode} {response.ReasonPhrase}).");
   await using var input=await response.Content.ReadAsStreamAsync(token);await using var output=File.Create(zip);await input.CopyToAsync(output,token);
  }
  if(!string.IsNullOrEmpty(update.ShaUrl)){
   string expected;
   using(var request=new HttpRequestMessage(HttpMethod.Get,update.ShaUrl)){
    Authorize(request);
    using var response=await Http.SendAsync(request,token);
    if(!response.IsSuccessStatusCode)throw new UpdateException("The update checksum could not be downloaded.");
    expected=(await response.Content.ReadAsStringAsync(token)).Trim().Split(' ',2)[0].ToLowerInvariant();
   }
   using var stream=File.OpenRead(zip);string actual=Convert.ToHexString(await SHA256.HashDataAsync(stream,token)).ToLowerInvariant();
   if(actual!=expected)throw new UpdateException("The update file failed its SHA-256 check.");
  }
  string extract=Path.Combine(folder,"files");
  ZipFile.ExtractToDirectory(zip,extract);
  string? exe=Directory.EnumerateFiles(extract,"LiteCam.exe",SearchOption.AllDirectories).FirstOrDefault();
  if(exe==null)throw new UpdateException("The update archive does not contain LiteCam.exe.");
  return Path.GetDirectoryName(exe)!;
 }
 internal static void Apply(string sourceRoot){
  string script=Path.Combine(sourceRoot,"scripts","apply-update.ps1");
  if(!File.Exists(script))throw new UpdateException("The update archive is missing scripts/apply-update.ps1.");
  string target=AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar);
  string args="-NoProfile -ExecutionPolicy Bypass -File \""+script+"\" -ProcessId "+Environment.ProcessId+" -Source \""+sourceRoot+"\" -Target \""+target+"\" -Exe \"LiteCam.exe\"";
  var info=new ProcessStartInfo("powershell.exe"){UseShellExecute=true,WindowStyle=ProcessWindowStyle.Hidden,Arguments=args};
  var process=Process.Start(info);
  if(process==null)throw new UpdateException("The update helper could not be started.");
 }
}
