# Todas las suites del banco, en un comando.
#
# Cinco invocaciones distintas con su PATH y sus variables no son repetibles: se
# olvida una y el verde es parcial. Esto compila y corre las cinco, y devuelve
# codigo distinto de cero si alguna falla.
#
#   .\run_tests.ps1            corre todo
#   .\run_tests.ps1 -NoBuild   corre lo que ya este construido
[CmdletBinding()]
param(
    [switch]$NoBuild
)

$ErrorActionPreference = "Stop"
$poc = Split-Path -Parent $PSScriptRoot
$build = Join-Path $poc "build_x64"
$bin = Join-Path $build "RelWithDebInfo"
$deps = Join-Path $poc ".deps\obs-deps-2026-07-15-x64\bin"
# Los analizadores y el generador de material viven fuera del banco desde s114:
# los usa tambien el arnes del producto, y poc/ esta ignorado por git.
$bench = Join-Path (Split-Path -Parent $poc) "tools\audio_bench"

# Los ejecutables de C++ cargan las DLL de FFmpeg de obs-deps, y los tests de
# decodificacion buscan el material por POC_MATERIAL_DIR.
$env:PATH = "$deps;$env:PATH"
$env:POC_MATERIAL_DIR = $PSScriptRoot

$failed = @()

if (-not $NoBuild) {
    Write-Host "== build" -ForegroundColor Cyan
    cmake --build $build --config RelWithDebInfo | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "BUILD FAILED" -ForegroundColor Red
        exit 1
    }
}

# El material tiene que existir antes de los tests que lo leen, y el generador
# lo reproduce byte a byte: regenerarlo no invalida ninguna toma anterior.
if (-not (Test-Path (Join-Path $PSScriptRoot "material-48000-plain.wav"))) {
    Write-Host "== material" -ForegroundColor Cyan
    # El cwd manda: el generador escribe donde se le ejecuta, y run_take.ps1
    # busca el material aqui.
    Push-Location $PSScriptRoot
    python (Join-Path $bench "make_material.py")
    Pop-Location
}

$suites = @(
    @{ Name = "loop_reader";     Exe = "poc-tests.exe" },
    @{ Name = "decode_to_ram";   Exe = "poc-decode-tests.exe" },
    @{ Name = "wasapi_format";   Exe = "poc-wasapi-tests.exe" },
    @{ Name = "loopback_probe";  Exe = "poc-loopback-tests.exe" },
    @{ Name = "producer";        Exe = "poc-producer-tests.exe" },
    @{ Name = "transport";       Exe = "poc-transport-tests.exe" },
    @{ Name = "push_mixer";      Exe = "poc-push-mixer-tests.exe" },
    @{ Name = "pull_mixer";      Exe = "poc-pull-mixer-tests.exe" }
)

foreach ($s in $suites) {
    $path = Join-Path $bin $s.Exe
    if (-not (Test-Path $path)) {
        Write-Host ("MISSING {0}" -f $s.Exe) -ForegroundColor Red
        $failed += $s.Name
        continue
    }
    $out = & $path 2>&1
    if ($LASTEXITCODE -eq 0) {
        $n = ($out | Select-String "^ok ").Count
        Write-Host ("PASS  {0,-16} {1} checks" -f $s.Name, $n) -ForegroundColor Green
    } else {
        Write-Host ("FAIL  {0}" -f $s.Name) -ForegroundColor Red
        $out | ForEach-Object { Write-Host "      $_" }
        $failed += $s.Name
    }
}

# Dos carpetas desde s114: los analizadores se fueron a tools/audio_bench y las
# sondas del banco se quedaron aqui. Correr una sola dejaria el verde a medias,
# que es exactamente lo que esta suite existe para evitar.
foreach ($dir in @($PSScriptRoot, $bench)) {
    $name = Split-Path -Leaf $dir
    Write-Host "== python ($name)" -ForegroundColor Cyan
    Push-Location $dir
    $py = & python -m pytest -q 2>&1
    $code = $LASTEXITCODE
    Pop-Location
    # 5 = pytest no recogio ningun test. Es el estado normal de una carpeta cuyas
    # suites se fueron, y no es un rojo; un rojo es 1.
    if ($code -eq 5) {
        Write-Host ("SKIP  py:{0,-11} sin tests" -f $name) -ForegroundColor DarkGray
        continue
    }
    if ($code -eq 0) {
        Write-Host ("PASS  {0,-16} {1}" -f "py:$name", ($py | Select-Object -Last 1)) -ForegroundColor Green
    } else {
        Write-Host ("FAIL  py:{0}" -f $name) -ForegroundColor Red
        $py | ForEach-Object { Write-Host "      $_" }
        $failed += "py:$name"
    }
}

if ($failed.Count -gt 0) {
    Write-Host ("`n{0} suite(s) en rojo: {1}" -f $failed.Count, ($failed -join ", ")) -ForegroundColor Red
    exit 1
}
Write-Host "`ntodas las suites en verde" -ForegroundColor Green
exit 0
