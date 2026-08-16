# B3: GO to sound, on one chain at a time.
#
# The source is armed, so it streams silence until the GO and what is measured
# is GO to sound with the queued silence in front -- which is why the buffer
# depth is published beside every figure and not folded into it.
param(
    [ValidateSet("ours", "obs")][string]$Chain = "ours",
    [int]$Shots = 10,
    [string]$Device = "{0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}",
    [string]$Material = "material-48000-burst.wav"
)

$ErrorActionPreference = "Stop"
$tools = $PSScriptRoot
$poc = Split-Path -Parent $tools
$deps = Join-Path $poc ".deps\obs-deps-2026-07-15-x64\bin"
$obs = "C:\Program Files (x86)\Steam\steamapps\common\OBS Studio\bin\64bit\obs64.exe"
$env:PATH = "$deps;$env:PATH"

if (Get-Process obs64 -ErrorAction SilentlyContinue) {
    Write-Error "OBS is already running; every take starts from a fresh launch"
    exit 1
}

$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $obs
$psi.WorkingDirectory = Split-Path $obs
$psi.UseShellExecute = $false
foreach ($e in [System.Environment]::GetEnvironmentVariables("Process").GetEnumerator()) {
    if ($e.Key -notlike "SPECTRA_*") { $psi.EnvironmentVariables[$e.Key] = [string]$e.Value }
}
$psi.EnvironmentVariables["SPECTRA_POC_FILE"] = Join-Path $tools $Material
$psi.EnvironmentVariables["SPECTRA_POC_ARMED"] = "1"
$psi.EnvironmentVariables["SPECTRA_POC_TRACE"] = Join-Path $env:TEMP "poc-b3-$Chain-trace.txt"
if ($Chain -eq "ours") {
    $psi.EnvironmentVariables["SPECTRA_POC_DEVICE"] = $Device
} else {
    $psi.EnvironmentVariables["SPECTRA_POC_MONITOR"] = "1"
}

"[b3-$Chain] launching OBS"
$proc = [System.Diagnostics.Process]::Start($psi)

$want = if ($Chain -eq "ours") { "\[poc\] device " } else { "\[poc\] clock thread started" }
$deadline = (Get-Date).AddSeconds(90)
$up = $false
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 700
    $log = Get-ChildItem "$env:APPDATA\obs-studio\logs" -Filter *.txt |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($log -and (Select-String -Path $log.FullName -Pattern $want -Quiet)) { $up = $true; break }
}
if (-not $up) { "[b3-$Chain] TIMEOUT waiting for '$want'"; $null = $proc.CloseMainWindow(); exit 2 }
"[b3-$Chain] up; buffer line:"
Select-String -Path $log.FullName -Pattern "\[poc\] device " | ForEach-Object { "  " + $_.Line }

Start-Sleep -Seconds 3
Push-Location $tools
python probe_latency.py $Device $Shots
Pop-Location

$null = $proc.CloseMainWindow()
if (-not $proc.WaitForExit(60000)) { "[b3-$Chain] WARNING: OBS did not exit" }
"[b3-$Chain] done"
