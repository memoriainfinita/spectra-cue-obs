# B2: clicks of our own device output against the OBS monitoring chain.
#
# Four takes of 30 s, ALTERNATED (A, B, A, B) and not two-and-two: anything that
# drifts over the session -- thermal state, another process waking up -- would
# otherwise land entirely on one of the two chains and be read as a difference
# between them.
#
# One chain open per take, which is the whole point:
#   A = our own output. SPECTRA_POC_DEVICE set, OBS monitoring left at NONE.
#   B = the OBS monitoring chain. No device, SPECTRA_POC_MONITOR set.
#
# Recorded with wasapi-manual's loopback, not with record_poc.py: that one
# creates a wasapi_output_capture inside OBS, and in OBS 32 a capture sharing
# the device with monitoring zeroes the mix buffers of sources in
# MONITOR_AND_OUTPUT (obs-audio.c:510-553, read in s109). Capturing the endpoint
# from outside has no such interaction.
param(
    [int]$Seconds = 30,
    [string]$Device = "{0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}",
    [string]$Material = "material-48000-plain.wav"
)

$ErrorActionPreference = "Stop"
$tools = $PSScriptRoot
$poc = Split-Path -Parent $tools
$bin = Join-Path $poc "build_x64\RelWithDebInfo"
$deps = Join-Path $poc ".deps\obs-deps-2026-07-15-x64\bin"
$obs = "C:\Program Files (x86)\Steam\steamapps\common\OBS Studio\bin\64bit\obs64.exe"
$env:PATH = "$deps;$env:PATH"

if (Get-Process obs64 -ErrorAction SilentlyContinue) {
    Write-Error "OBS is already running; every take starts from a fresh launch"
    exit 1
}

function Start-Obs([string]$chain, [string]$label) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $obs
    $psi.WorkingDirectory = Split-Path $obs
    $psi.UseShellExecute = $false
    foreach ($e in [System.Environment]::GetEnvironmentVariables("Process").GetEnumerator()) {
        if ($e.Key -notlike "SPECTRA_*") { $psi.EnvironmentVariables[$e.Key] = [string]$e.Value }
    }
    $psi.EnvironmentVariables["SPECTRA_POC_FILE"] = Join-Path $tools $Material
    $psi.EnvironmentVariables["SPECTRA_POC_TRACE"] = Join-Path $env:TEMP "poc-b2-$label-trace.txt"
    if ($chain -eq "ours") {
        $psi.EnvironmentVariables["SPECTRA_POC_DEVICE"] = $Device
    } else {
        $psi.EnvironmentVariables["SPECTRA_POC_MONITOR"] = "1"
    }
    $proc = [System.Diagnostics.Process]::Start($psi)

    # Wait for the plugin to say it is up, never a fixed sleep: the scene
    # collection load is what arms the channel and it does not take a constant
    # time.
    $want = if ($chain -eq "ours") { "\[poc\] device " } else { "\[poc\] round 4 started" }
    $deadline = (Get-Date).AddSeconds(90)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 700
        $log = Get-ChildItem "$env:APPDATA\obs-studio\logs" -Filter *.txt |
            Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($log -and (Select-String -Path $log.FullName -Pattern $want -Quiet)) { return $proc }
    }
    "  TIMEOUT waiting for '$want'"
    return $proc
}

$order = @("ours", "obs", "ours", "obs")
$results = @()
for ($i = 0; $i -lt $order.Count; $i++) {
    $chain = $order[$i]
    $label = "{0}-{1}" -f ($i + 1), $chain
    "== take $label"
    $proc = Start-Obs $chain $label
    Start-Sleep -Seconds 3          # let the chain settle before the floor window

    $wav = Join-Path $env:TEMP "b2-$label.wav"
    $out = & (Join-Path $bin "wasapi-manual.exe") loopback $Device $Seconds $wav 2>&1
    $out | ForEach-Object { "  $_" }

    $null = $proc.CloseMainWindow()
    if (-not $proc.WaitForExit(60000)) { "  WARNING: OBS did not exit" }
    Start-Sleep -Seconds 2
    $results += $wav
}

""
"wavs:"
$results | ForEach-Object { "  $_" }
