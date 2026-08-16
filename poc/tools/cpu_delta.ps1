# A4: CPU cost of the clock and the delivery, as a delta inside the PoC itself.
#
# Not compared against the 26% of a core that s105 measured on the product: that
# figure includes the engine running, and this bench has no engine. The only
# honest comparison is the same delta measured on an ffmpeg_source in the same
# batch, on this machine, in consecutive takes -- never both sounding at once,
# which would measure the sum instead of each one.
#
# SPECTRA_POC_DERIVE must be UNSET for these takes: the derivation writes every
# block to disk, and with it on this measures the write as well as the clock.
#
# Usage: .\cpu_delta.ps1 [-Seconds 30] [-Label "S1"]
param(
    [int]$Seconds = 30,
    [string]$Label = "take"
)

$p = Get-Process obs64 -ErrorAction SilentlyContinue
if (-not $p) { Write-Error "OBS is not running"; exit 1 }

$cores = (Get-CimInstance Win32_ComputerSystem).NumberOfLogicalProcessors

function Measure-Cpu([int]$secs) {
    $proc = Get-Process obs64
    $t0 = $proc.TotalProcessorTime
    $w0 = Get-Date
    Start-Sleep -Seconds $secs
    $proc.Refresh()
    $t1 = $proc.TotalProcessorTime
    $w1 = Get-Date
    $cpuMs = ($t1 - $t0).TotalMilliseconds
    $wallMs = ($w1 - $w0).TotalMilliseconds
    return [math]::Round(100.0 * $cpuMs / $wallMs, 1)   # percent of ONE core
}

"[$Label] midiendo $Seconds s sobre $cores hilos logicos"
$pct = Measure-Cpu $Seconds
"[$Label] CPU del proceso: $pct % de un nucleo"
"[$Label] (para el delta, restar la toma en reposo medida igual)"
