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
#   .\run_take.ps1 -Round4 -Label c1             # round 4: the C1 path
#   .\run_take.ps1 -Instances 0 -Label idle      # no round 4/5 at all
#
# Round 4 and round 5 are different paths, and the switch is which variable is
# set: SPECTRA_POC_INSTANCES selects round 5, whose instances are indexed from
# ONE, and its absence selects round 4, which is index zero. Only index zero
# writes a derivation. Asking for -Instances 1 to get "one instance of the loop"
# silently ran round 5 and produced no derivation at all (s114).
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
    [string]$Mmcss = "",
    # Derivation path. What the PoC handed over, before its resampler, so it can
    # be read by the same analyzers as the product's bus tap (s114).
    [string]$Derive = "",
    # Round 4 (the C1 path) instead of round 5. See the note in the header.
    [switch]$Round4,
    # Round 6: N members with our own clock mixing into one bus. F1 pushes from a
    # clock thread per member into the copy of the product's mixer; F2 pulls every
    # member from one bus clock. Empty leaves rounds 4 and 5 exactly as they were.
    [ValidateSet("", "F1", "F2")]
    [string]$Round6 = "",
    [int]$Members = 4,
    # E4: "id@ms", the member that leaves and when.
    [string]$MemberStop = "",
    [switch]$NoDerive,
    # E3's floor: the long material played once, so the take has no seam at all.
    [switch]$Control,
    # F2 only: the member that is pushed instead of pulled, standing in for a
    # video cue or an OBS source. -1 leaves every member native.
    [int]$Foreign = -1,
    # Skip the CPU windows. They are E5's instrument and they cost
    # CpuSettle + CpuWindow * CpuRepeats seconds, which is 130 s here: a take
    # asked for with -Seconds 60 ran for 130 and the control take outlived its
    # own 90 s of material. Only the E5 takes need them.
    [switch]$NoCpu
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
if ($Instances -gt 0 -or $Round4) {
    $psi.EnvironmentVariables["SPECTRA_POC_FILE"] = Join-Path $tools $Material
    # Absent for round 4: its presence is what selects round 5.
    if ($Instances -gt 0) { $psi.EnvironmentVariables["SPECTRA_POC_INSTANCES"] = "$Instances" }
    $psi.EnvironmentVariables["SPECTRA_POC_TRACE"] = $tracebase
    if ($Device) { $psi.EnvironmentVariables["SPECTRA_POC_DEVICE"] = $Device }
    if ($Exclusive) { $psi.EnvironmentVariables["SPECTRA_POC_EXCLUSIVE"] = "1" }
    if ($Armed) { $psi.EnvironmentVariables["SPECTRA_POC_ARMED"] = "1" }
    if ($Mmcss) { $psi.EnvironmentVariables["SPECTRA_POC_MMCSS"] = $Mmcss }
    if ($Derive) {
        Remove-Item $Derive -Force -ErrorAction SilentlyContinue
        $psi.EnvironmentVariables["SPECTRA_POC_DERIVE"] = $Derive
    }
}
if ($Round6) {
    $psi.EnvironmentVariables["SPECTRA_POC_ROUND6"] = $Round6
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBERS"] = "$Members"
    $tones = @(400, 600, 1000, 1500)[0..($Members - 1)]
    # -Control swaps the material for the 90 s files and disables every region.
    $stem = if ($Control) { "control" } else { "member" }
    $i = 0
    $files = @()
    foreach ($hz in $tones) {
        $files += Join-Path $tools ("{0}-{1}-{2}hz.wav" -f $stem, $i, $hz)
        $i++
    }
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_FILES"] = ($files -join ";")
    # Spans 2000, 1500, 1300 and 1100 ms: pairwise non-multiple, so no two
    # members' seams ever land together, and every span is a whole number of
    # cycles of that member's tone (96000/120, 72000/80, 62400/48, 52800/32).
    $regions = @("1000-3000", "1000-2500", "500-1800", "500-1600")[0..($Members - 1)]
    # An inverted region disables looping in LoopReader (poc/src/loop_reader.h:19).
    if ($Control) { $regions = @("0-0") * $Members }
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_REGIONS"] = ($regions -join ";")
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_CENSUS"] = "$tracebase.census"
    # E1's only instrument. The OBS log cannot serve: its audio buffer is
    # monotonic and stops logging once it caps, and the lines that do appear may
    # belong to another source.
    $psi.EnvironmentVariables["SPECTRA_POC_TRACE"] = $tracebase
    if ($Foreign -ge 0) { $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_FOREIGN"] = "$Foreign" }
    if ($MemberStop) { $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_STOP_MS"] = $MemberStop }
    if (-not $NoDerive) {
        $psi.EnvironmentVariables["SPECTRA_POC_BUS_DERIVE"] = "$tracebase.bus.wav"
    }
}

# The logs that exist BEFORE the launch. Without this the wait below matches the
# previous take's log -- its marker is already in there -- and the take reports
# another run's buffering counts as its own. Measured: the idle take read the
# log of the take before it.
$before = @(Get-ChildItem $logdir -Filter *.txt | Select-Object -ExpandProperty Name)

if ($Round6) {
    "[$Label] launching OBS: round 6, frontier $Round6, $Members members$(if ($Control) { ', control' })$(if ($Foreign -ge 0) { ", foreign member $Foreign" })"
} else {
    "[$Label] launching OBS with $Instances instance(s)"
}
$proc = [System.Diagnostics.Process]::Start($psi)

# The take starts when the plugin says it started, not after a fixed sleep: the
# scene collection load is what arms the channels and it does not take a
# constant time.
$deadline = (Get-Date).AddSeconds(90)
$log = $null
# "Loaded scenes:" is written by the scene-collection load, which is the same
# event that arms the round-5 channels: for the idle take it marks the same
# moment the plugin line marks for the others.
# Round 6 waits for its own line and not for "Loaded scenes:", which is written
# BEFORE the frontend event that starts it: waiting on the generic marker would
# begin the take before the members exist, and would not notice a round that
# refused to start. The frontier and the member count are in the pattern so a
# take cannot silently measure a configuration nobody asked for -- which is what
# -Instances 1 did in s114.
$want = if ($Round6) { "\[poc\] round 6 started: frontier $Round6, $Members members" }
        elseif ($Instances -gt 0) { "\[poc\] round 5: $Instances instances" }
        elseif ($Round4) { "\[poc\] round 4 started" }
        else { "Loaded scenes:" }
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

$measured = 0
if ($NoCpu) {
    "[$Label] CPU windows skipped"
} else {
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
    $measured = $CpuSettle + ($CpuWindow * $CpuRepeats)
}

$rest = $Seconds - $measured
if ($rest -gt 0) { Start-Sleep -Seconds $rest }
if ($rest -lt 0) {
    "[$Label] NOTE: the CPU windows take $measured s, so this take ran $measured s and not $Seconds"
}

# WM_CLOSE, never Stop-Process: a killed OBS leaves the unclean-shutdown dialog
# in the way of the next take, and the traces are only flushed on destroy.
$null = $proc.CloseMainWindow()
if (-not $proc.WaitForExit(60000)) { "[$Label] WARNING: OBS did not exit in 60 s" }

$text = Get-Content $log.FullName
$buf = ($text | Select-String -Pattern "adding \d+ milliseconds of audio buffering").Count
$restart = ($text | Select-String -Pattern "Restarting source audio").Count
"[$Label] log: 'adding N milliseconds' x$buf, 'Restarting source audio' x$restart"
if ($Derive) {
    if (Test-Path $Derive) {
        "[$Label] derived: $Derive  $([math]::Round((Get-Item $Derive).Length/1KB)) KB"
    } else {
        "[$Label] NO DERIVATION -- the tap never wrote; nothing to measure"
    }
}
if ($Round6) {
    # The same check the derivation of rounds 4 and 5 gets. A zero-byte file
    # reads exactly like a tap that never wrote, which is what a colon in the
    # bus name produced in s114 by sending it into an NTFS alternate data stream.
    $bus = "$tracebase.bus.wav"
    if ($NoDerive) {
        "[$Label] derivation off by request"
    } elseif ((Test-Path $bus) -and (Get-Item $bus).Length -gt 44) {
        # Past the header, and against how long the take actually ran. "More
        # than a header" was the whole check until s121, and it passes a take
        # that wrote three seconds of the sixty it was asked for -- which then
        # reads as a short file rather than as a take that failed.
        $ran = if ($measured -gt 0) { $measured } else { $Seconds }
        $bytes = (Get-Item $bus).Length - 44
        $want = 48000 * $ran * 2
        "[$Label] bus derivation: $bus  $([math]::Round($bytes/1KB)) KB, " +
            "$([math]::Round($bytes / 96000.0, 1)) s of the $ran s asked"
        if ($bytes -lt $want * 0.9) {
            "[$Label] WARNING: the derivation is short -- the take did not " +
                "record what it played, and nothing measured off it is about the whole take"
        }
    } else {
        "[$Label] NO BUS DERIVATION -- the tap never wrote; nothing to measure"
    }
    $silent = ($text | Select-String -Pattern "ran out of material").Count
    if ($silent) { "[$Label] WARNING: $silent member(s) ran out of material -- see the log" }
    $promoted = ($text | Select-String -Pattern "promoted to clock").Count
    if ($promoted) { "[$Label] clock promotions: $promoted" }
}
$traces = Get-ChildItem "$tracebase*" -ErrorAction SilentlyContinue
"[$Label] traces: $($traces.Count) file(s)"
foreach ($t in $traces) { "  $($t.Name)  $([math]::Round($t.Length/1KB)) KB" }
"[$Label] logfile: $($log.FullName)"
