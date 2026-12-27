$ErrorActionPreference='Stop'
$kit="${env:ProgramFiles(x86)}\Windows Kits\10"
$nu="$HOME\.nuget\packages"
$libs=@('microsoft.windowsappsdk.runtime/1.8.260710003','microsoft.web.webview2/1.0.4022.49','microsoft.windowsappsdk.foundation/1.8.260709000','microsoft.windowsappsdk.winui/1.8.260709004','microsoft.windowsappsdk.interactiveexperiences/1.8.260708001')
$metadata=@()
foreach($lib in $libs){
  $name,$version=$lib.Split('/')
  if(!(Test-Path "$nu/$lib")){
    New-Item -ItemType Directory -Force deps | Out-Null
    Invoke-WebRequest "https://api.nuget.org/v3-flatcontainer/$name/$version/$name.$version.nupkg" -OutFile "deps/$name.zip"
    Expand-Archive "deps/$name.zip" "$nu/$lib"
  }
  if($name.EndsWith(".runtime")){continue}
  $folder="$nu/$lib/metadata"
  if($name.EndsWith('interactiveexperiences')){$folder+='/10.0.18362.0'}
  if($name.EndsWith("webview2")){$folder="$nu/$lib/lib/Microsoft.Web.WebView2.Core.winmd"}
  $metadata+=@('-in',$folder)
}
& "$kit/bin/10.0.26100.0/x64/cppwinrt.exe" -in "$kit/UnionMetadata/10.0.26100.0/Windows.winmd" @metadata -out build/generated -overwrite
if($LASTEXITCODE){throw 'C++ projection failed'}
