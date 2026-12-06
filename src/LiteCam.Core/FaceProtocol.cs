using System.Buffers.Binary;
using System.Globalization;
using System.Text;
namespace LiteCam.Core;
public static class FaceProtocol {
 // iFacialMocap v1 percentages -> VRChat Unified Expressions indices. Unsupported keys stay zero.
 static readonly Dictionary<string,int[]> Map=new(StringComparer.Ordinal){
 ["eyeLookOut_R"]=[0],["eyeLookIn_R"]=[1],["eyeLookUp_R"]=[2],["eyeLookDown_R"]=[3],
 ["eyeLookOut_L"]=[4],["eyeLookIn_L"]=[5],["eyeLookUp_L"]=[6],["eyeLookDown_L"]=[7],
 ["eyeBlink_R"]=[8],["eyeBlink_L"]=[9],["eyeSquint_R"]=[14],["eyeSquint_L"]=[15],
 ["eyeWide_R"]=[16],["eyeWide_L"]=[17],["browDown_R"]=[20],["browDown_L"]=[21],
 ["browInnerUp"]=[22,23],["browOuterUp_R"]=[24],["browOuterUp_L"]=[25],
 ["cheekSquint_R"]=[30],["cheekSquint_L"]=[31],["cheekPuff"]=[32,33],
 ["jawOpen"]=[36],["jawRight"]=[37],["jawLeft"]=[38],["jawForward"]=[39],["mouthClose"]=[43],
 ["mouthRollUpper"]=[44,45],["mouthRollLower"]=[46,47],["mouthFunnel"]=[50,51,52,53],
 ["mouthPucker"]=[54,55,56,57],["mouthUpperUp_R"]=[58],["mouthUpperUp_L"]=[59],
 ["noseSneer_R"]=[62],["noseSneer_L"]=[63],["mouthLowerDown_R"]=[64],["mouthLowerDown_L"]=[65],
 ["mouthRight"]=[66,68],["mouthLeft"]=[67,69],["mouthSmile_R"]=[70],["mouthSmile_L"]=[71],
 ["mouthFrown_R"]=[74],["mouthFrown_L"]=[75],["mouthStretch_R"]=[76],["mouthStretch_L"]=[77],
 ["mouthDimple_R"]=[78],["mouthDimple_L"]=[79],["mouthShrugUpper"]=[80],["mouthShrugLower"]=[81],
 ["mouthPress_R"]=[82],["mouthPress_L"]=[83],["tongueOut"]=[86]};
 public static bool TryParse(ReadOnlySpan<byte> data,out float[] values){
  values=new float[102];if(data.Length==0||data.Length>16384)return false;
  int found=0;
  foreach(var entry in Encoding.UTF8.GetString(data).Split('|')){
   int sep=entry.IndexOf('-');if(sep<=0)continue;string key=entry[..sep];
   if(!Map.TryGetValue(key,out var indices)){
    // iFacialMocap documents jawLeft/mouthRight, while ARKit callers use eyeBlinkLeft-style
    // suffixes. Prefer an exact key, then translate only the ARKit suffix form.
    string? alias=key.EndsWith("Left",StringComparison.Ordinal)?key[..^4]+"_L":
                 key.EndsWith("Right",StringComparison.Ordinal)?key[..^5]+"_R":null;
    if(alias==null||!Map.TryGetValue(alias,out indices))continue;
   }
   if(!float.TryParse(entry.AsSpan(sep+1),NumberStyles.Float,CultureInfo.InvariantCulture,out float value)||!float.IsFinite(value))return false;
   value=Math.Clamp(value/100f,0,1);foreach(int i in indices)values[i]=value;found++;
  }return found>0;
 }
 public static byte[] Encode(ReadOnlySpan<float> values){
  if(values.Length!=102)throw new ArgumentException("Expected 102 expressions.");
  byte[] result=new byte[132];Encoding.ASCII.GetBytes("/tracking/face/v1").CopyTo(result,0);result[20]=44;result[21]=98;BinaryPrimitives.WriteInt32BigEndian(result.AsSpan(24),102);
  for(int i=0;i<102;i++)result[28+i]=(byte)Math.Round(Math.Clamp(float.IsFinite(values[i])?values[i]:0,0,1)*255);
  return result;
 }
}
