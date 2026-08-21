# Todas las suites de la app, en un comando.
#
# Son cinco, en tres lenguajes y con dos sistemas de build, y cada una pide su
# invocacion: los tests del host no arrancan sin las DLL de obs-deps en el PATH,
# los de UI fallan si se les pasa el directorio en vez del glob, y el banco de
# Python corre desde su propia carpeta. Correrlas a mano es olvidarse de una y
# llamar verde a lo que solo esta a medias.
#
# El PoC tiene el suyo (poc/tools/run_tests.ps1) y mide otra cosa: su aparato
# esta aparcado con el propio PoC.
#
#   .\run_tests.ps1            corre todo
#   .\run_tests.ps1 -NoBuild   corre lo que ya este construido
[CmdletBinding()]
param(
    [switch]$NoBuild
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$deps = Join-Path $repo "poc\.deps\obs-deps-2026-07-15-x64"

# Sin esto el exe de tests del host sale con codigo 53 y sin imprimir nada, que
# no se distingue de un fallo del arnes (s119).
$env:PATH = "$deps\bin;$env:PATH"

$failed = @()

function Invoke-Suite($name, $block) {
    Write-Host "== $name" -ForegroundColor Cyan
    $out = & $block 2>&1
    # El recuento y no la ultima linea: Catch2 termina con una linea en blanco y
    # node con una duracion, asi que "lo ultimo que dijo" no dice cuanto corrio.
    $sum = ($out | Select-String "All tests passed|^assertions:|passed in| (pass|fail) [0-9]+" |
            ForEach-Object { $_.ToString().Trim() }) -join "  "
    if (-not $sum) { $sum = ($out | Where-Object { $_ -match "[^ ]" } | Select-Object -Last 1) }
    if ($LASTEXITCODE -eq 0) {
        Write-Host ("PASS  {0,-12} {1}" -f $name, $sum) -ForegroundColor Green
    } else {
        Write-Host ("FAIL  {0}" -f $name) -ForegroundColor Red
        $out | ForEach-Object { Write-Host "      $_" }
        $script:failed += $name
    }
}

if (-not $NoBuild) {
    # El prefijo entra en la configuracion: sin el, las piezas sobre FFmpeg
    # quedan fuera del target de tests y la suite pasa sin haberlas mirado.
    if (-not (Test-Path (Join-Path $repo "core\build"))) {
        cmake -S (Join-Path $repo "core") -B (Join-Path $repo "core\build") | Out-Null
    }
    if (-not (Test-Path (Join-Path $repo "host\build"))) {
        cmake -S (Join-Path $repo "host") -B (Join-Path $repo "host\build") `
            -D "CMAKE_PREFIX_PATH=$deps" | Out-Null
    }
    foreach ($b in @("core\build", "host\build")) {
        Write-Host "== build $b" -ForegroundColor Cyan
        $out = cmake --build (Join-Path $repo $b) --config Debug 2>&1
        # Por ": error" y nunca por la ultima linea: un build que fallo en medio
        # la termina igual de contento, y lo que se mide despues es el binario
        # viejo (s121).
        if ($LASTEXITCODE -ne 0 -or ($out | Select-String ": error")) {
            Write-Host "BUILD FAILED: $b" -ForegroundColor Red
            $out | Select-String ": error" | ForEach-Object { Write-Host "      $_" }
            exit 1
        }
    }
}

Invoke-Suite "core" { & (Join-Path $repo "core\build\Debug\spectra-core-tests.exe") }
Invoke-Suite "host" { & (Join-Path $repo "host\build\Debug\spectra-host-tests.exe") }

Invoke-Suite "ui" {
    Push-Location (Join-Path $repo "host\data\ui")
    # El glob y no el directorio: pasarle el directorio falla (s77).
    node --test *.test.mjs
    Pop-Location
}

Invoke-Suite "shot-log" {
    Push-Location (Join-Path $repo "examples\shot-log")
    node --test *.test.mjs
    Pop-Location
}

Invoke-Suite "bench" {
    Push-Location (Join-Path $repo "tools\audio_bench")
    python -m pytest -q
    Pop-Location
}

if ($failed.Count -gt 0) {
    Write-Host ("`n{0} suite(s) en rojo: {1}" -f $failed.Count, ($failed -join ", ")) -ForegroundColor Red
    exit 1
}
Write-Host "`ntodas las suites en verde" -ForegroundColor Green
exit 0
