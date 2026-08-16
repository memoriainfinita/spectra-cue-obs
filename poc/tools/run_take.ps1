# One take of the bench: launch OBS clean, let it run, measure CPU, close it.
#
# OBS is relaunched for every take and never reused. Not tidiness: the global
# audio buffer of OBS is monotonic (total_buffering_ticks is never reset
# anywhere in libobs), so one late block from any source leaves its latency in
# place for the rest of the session and, with the cap reached,
# add_audio_buffering stops logging altogether. A take taken on a session that
# already buffered cannot say anything about buffering.
#
# The environment is built explicitly rather than inherited: SPECTRA_POC_*
# variables from an earlier launch survive in the harness and a take came out in
# a configuration nobody asked for.
#
# Usage:
#   .\run_take.ps1 -Instances 4 -Label r5-n4
#   .\run_take.ps1 -Instances 0 -Label idle      # no round 4/5 at all
param(
    [int]$Instances = 0,
    [string]$Label = "take",
    [int]$Seconds = 150,
    [int]$CpuSettle = 30,
    [int]$CpuWindow = 20,
    [int]$CpuRepeats = 5,
    [string]$Material = "material-48000-plain.wav",
    # Round 5 question 2: with a device id set, the producer takes its cadence
    # from the device instead of from its own clock. Unset is the round 4 path,
    # unchanged, which is what keeps every earlier take comparable.
    [string]$Device = "",
    [switch]$Exclusive,
    [switch]$Armed,
    [string]$Mmcss = ""
)

$ErrorActionPreference = "Stop"
$tools = $PSScriptRoot
$obs = "C:\Program Files (x86)\Steam\steamapps\common\OBS Studio\bin\64bit\obs64.exe"
$logdir = "$env:APPDATA\obs-studio\logs"

if (Get-Process obs64 -ErrorAction SilentlyContinue) {
    Write-Error "OBS is already running; every take starts from a fresh launch"
    exit 1
}
if (-not (Test-Path $obs)) { Write-Error "obs64.exe not found at $obs"; exit 1 }

$tracebase = Join-Path $env:TEMP "poc-$Label-trace.txt"
Remove-Item "$tracebase*" -Force -ErrorAction SilentlyContinue

$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $obs
$psi.WorkingDirectory = Split-Path $obs
$psi.UseShellExecute = $false
foreach ($e in [System.Environment]::GetEnvironmentVariables("Process").GetEnumerator()) {
    if ($e.Key -notlike "SPECTRA_*") { $psi.EnvironmentVariables[$e.Key] = [string]$e.Value }
}
if ($Instances -gt 0) {
    $psi.EnvironmentVariables["SPECTRA_POC_FILE"] = Join-Path $tools $Material
    $psi.EnvironmentVariables["SPECTRA_POC_INSTANCES"] = "$Instances"
    $psi.EnvironmentVariables["SPECTRA_POC_TRACE"] = $tracebase
    if ($Device) { $psi.EnvironmentVariables["SPECTRA_POC_DEVICE"] = $Device }
    if ($Exclusive) { $psi.EnvironmentVariables["SPECTRA_POC_EXCLUSIVE"] = "1" }
    if ($Armed) { $psi.EnvironmentVariables["SPECTRA_POC_ARMED"] = "1" }
    if ($Mmcss) { $psi.EnvironmentVariables["SPECTRA_POC_MMCSS"] = $Mmcss }
}

# The logs that exist BEFORE the launch. Without this the wait below matches the
# previous take's log -- its marker is already in there -- and the take reports
# another run's buffering counts as its own. Measured: the idle take read the
# log of the take before it.
$before = @(Get-ChildItem $logdir -Filter *.txt | Select-Object -ExpandProperty Name)

"[$Label] launching OBS with $Instances instance(s)"
$proc = [System.Diagnostics.Process]::Start($psi)

# The take starts when the plugin says it started, not after a fixed sleep: the
# scene collection load is what arms the channels and it does not take a
# constant time.
$deadline = (Get-Date).AddSeconds(90)
$log = $null
# "Loaded scenes:" is written by the scene-collection load, which is the same
# event that arms the round-5 channels: for the idle take it marks the same
# moment the plugin line marks for the others.
$want = if ($Instances -gt 0) { "\[poc\] round 5: $Instances instances" } else { "Loaded scenes:" }
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 500
    $log = Get-ChildItem $logdir -Filter *.txt |
        Where-Object { $before -notcontains $_.Name } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($log -and (Select-String -Path $log.FullName -Pattern $want -Quiet)) { break }
    $log = $null
}
if (-not $log) {
    "[$Label] TIMEOUT waiting for '$want' -- OBS may be showing a dialog"
    $newest = Get-ChildItem $logdir -Filter *.txt | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($newest) { "[$Label] newest log: $($newest.FullName)" }
    exit 2
}
"[$Label] up; log $($log.Name)"

Start-Sleep -Seconds $CpuSettle
# Several consecutive windows rather than one. A single window read 26.6% for
# two instances and 32.3% for one, which is not a measurement of N: the spread
# has to be visible before any of these numbers can be compared.
$p = Get-Process obs64
$samples = @()
for ($i = 0; $i -lt $CpuRepeats; $i++) {
    $p.Refresh()
    $t0 = $p.TotalProcessorTime; $w0 = Get-Date
    Start-Sleep -Seconds $CpuWindow
    $p.Refresh()
    $samples += [math]::Round(100.0 * ($p.TotalProcessorTime - $t0).TotalMilliseconds / ((Get-Date) - $w0).TotalMilliseconds, 1)
}
$sorted = $samples | Sort-Object
$median = $sorted[[int]($sorted.Count / 2)]
"[$Label] CPU windows ($CpuWindow s each): $($samples -join ', ') % of one core"
"[$Label] CPU median: $median %  min $($sorted[0])  max $($sorted[-1])"

$rest = $Seconds - $CpuSettle - ($CpuWindow * $CpuRepeats)
if ($rest -gt 0) { Start-Sleep -Seconds $rest }

# WM_CLOSE, never Stop-Process: a killed OBS leaves the unclean-shutdown dialog
# in the way of the next take, and the traces are only flushed on destroy.
$null = $proc.CloseMainWindow()
if (-not $proc.WaitForExit(60000)) { "[$Label] WARNING: OBS did not exit in 60 s" }

$text = Get-Content $log.FullName
$buf = ($text | Select-String -Pattern "adding \d+ milliseconds of audio buffering").Count
$restart = ($text | Select-String -Pattern "Restarting source audio").Count
"[$Label] log: 'adding N milliseconds' x$buf, 'Restarting source audio' x$restart"
$traces = Get-ChildItem "$tracebase*" -ErrorAction SilentlyContinue
"[$Label] traces: $($traces.Count) file(s)"
foreach ($t in $traces) { "  $($t.Name)  $([math]::Round($t.Length/1KB)) KB" }
"[$Label] logfile: $($log.FullName)"
