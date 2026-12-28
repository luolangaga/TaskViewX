Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class TVXDiag {
 [DllImport("user32.dll",CharSet=CharSet.Unicode)]public static extern IntPtr FindWindow(string c,string n);
 [DllImport("user32.dll")]public static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr a,IntPtr b,uint f,uint ms,out UIntPtr result);
}
'@
function Read-TaskViewXState{
$window=[TVXDiag]::FindWindow('TaskViewX.Controller.1','TaskViewX')
$names="State","Packets","Reports","Batches","Repairs","Resets","MaxQueueMs","GestureFlags","Registered","AxisEvents","ScreenReports","ScreenMulti","ShellRouted","ScreenActive","FocusTimeouts","DesktopTimeouts","LiveRealigns","ShellHidden","ReportAgeMs","MultiAgeMs","AxisAgeMs","BatchesOver250Ms","HiddenStarts","MinimizeStarts","MinimizeCompleted","MinimizeFrames","MinimizeArmed","MinimizeEnabled","MinimizeMatches","GhostOffers","GhostActivations","MinimizeBands","IconMapped","RestoreAnimations","FrameGapMs","DockX","DockY","DockTargets","AnimationMs","GenieCachedWindows","GenieCacheBytes","GenieLargestBytes","GenieCaptured","GenieMisses","GenieReused","GenieStatus"
$data=[ordered]@{}
foreach($i in -1..44){
$value=[UIntPtr]::Zero
$r=[TVXDiag]::SendMessageTimeout($window,(0x807c-[int]($i -lt 0)),[intptr]($i+0),[intptr]::Zero,3,450,[ref]$value)
$data[$names[$i+1]]=if($r){$value.ToUInt64()}else{-1}
}
[pscustomobject]$data
}
Read-TaskViewXState
