param([string]$PresentMon)
$ErrorActionPreference='Stop'
if(!(Test-Path $PresentMon)){throw 'PresentMon 2 x64 required'}
$results=(New-Item -ItemType Directory -Force build/perf).FullName
$wpt="${env:ProgramFiles(x86)}\Windows Kits\10\Windows Performance Toolkit"
$trace=Join-Path $results 'taskview.etl'
$session="TaskViewX-$PID"
logman start $session -ets -p "{a7a16184-384a-4521-a18d-5566a3bc2105}" 0xffffffffffffffff 5 -o $trace -ow
if($LASTEXITCODE){throw 'ETW session failed'}
try {
 $p=Start-Process build/Release/TaskViewX.exe -ArgumentList '--bench' -PassThru -WindowStyle Hidden
 $mon=Start-Process $PresentMon -ArgumentList "--process_id $($p.Id) --v1_metrics --no_track_gpu --no_track_input --session_name $session-PM --timed 15 --terminate_after_timed --no_console_stats --output_file frames.csv" -WindowStyle Hidden -WorkingDirectory $results -PassThru -RedirectStandardError "$results/pm.log"
 Start-Sleep -Milliseconds 700
$p.WaitForExit()
 $mon.WaitForExit()
 "App exit $($p.ExitCode) PresentMon exit $($mon.ExitCode)"
} finally {logman stop $session -ets}
(Get-Content "$wpt/Catalog/TelemetryEvents.wpaProfile" -Raw) -replace 'InitialFilterQuery="[^"]*"','InitialFilterQuery=""' | Set-Content "$results/events.wpaProfile"
& "$wpt/wpaexporter.exe" -i $trace -profile "$results/events.wpaProfile" -outputfolder $results > "$results/export.log"
Get-ChildItem $results | Select-Object Name,Length
