param([string]$PresentMon)
$ErrorActionPreference='Stop'
$results=(New-Item -ItemType Directory -Force build/dxgi).FullName
$session="TaskViewX-DXGI-$PID"
$etl="$results/dxgi.etl"
logman start $session -ets -p Microsoft-Windows-DXGI 0xffffffffffffffff 5 -bs 256 -nb 32 128 -o $etl -ow
if($LASTEXITCODE){throw 'DXGI capture failed'}
try{
 $p=Start-Process build/Release/TaskViewX.exe -ArgumentList '--demo-alt' -WindowStyle Hidden -PassThru -Wait
 $p.Id | Set-Content "$results/pid.txt"
} finally {logman stop $session -ets}
& $PresentMon --etl_file $etl --process_id $p.Id --no_track_display --no_track_gpu --no_track_input --v1_metrics --output_file "$results/frames.csv" --no_console_stats 2> "$results/pm.log"
if(Test-Path "$results/frames.csv"){Get-Content "$results/frames.csv" -TotalCount 3}
else{
 Write-Warning 'PresentMon did not export a frame table. Reporting DXGI 178 CPU call intervals only.'
 tracerpt $etl -of CSV -o "$results/events.csv" -y | Out-Null
 $hex='0x{0:X8}' -f $p.Id
 $stamp=@(Get-Content "$results/events.csv" | Select-String $hex | Where-Object Line -match 'Start , +178,' | ForEach-Object {[long]$_.Line.Split(',')[16]})
 $delta=for($i=1;$i -lt $stamp.Count;$i++){($stamp[$i]-$stamp[$i-1])/10000}
 $delta | Set-Content "$results/dxgi-ms.txt"
}
