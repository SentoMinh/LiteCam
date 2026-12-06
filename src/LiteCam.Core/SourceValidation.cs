namespace LiteCam.Core;
public static class SourceValidation {
 public static Uri ReceiverUri(string value){
  if(!Uri.TryCreate(value.Trim(),UriKind.Absolute,out var uri)||uri.Scheme!="https"||uri.Port!=443||!string.IsNullOrEmpty(uri.UserInfo)||uri.Host is not ("vdo.ninja" or "www.vdo.ninja"))throw new ArgumentException("Paste an HTTPS VDO.Ninja receiver link (https://vdo.ninja/?view=...).");
  if(!uri.Query.TrimStart('?').Split('&').Any(p=>p.StartsWith("view=",StringComparison.OrdinalIgnoreCase)&&p.Length>5))throw new ArgumentException("Use the receiver/view link, not the phone's publishing link.");
  return uri;
 }
}
