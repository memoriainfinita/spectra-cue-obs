# Every suite of the app, in one command.
#
# There are five, in three languages and with two build systems, and each needs its
# own invocation: the host tests do not start without the obs-deps DLLs on the PATH,
# the UI ones fail when given the directory instead of the glob, and the Python
# bench runs from its own folder. Running them by hand means forgetting one and
# calling green what is only half done.
#
#   .\run_tests.ps1            builds and runs everything
#   .\run_tests.ps1 -NoBuild   runs what is already built
[CmdletBinding()]
param(
    [switch]$NoBuild
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$deps = Join-Path $repo "poc\.deps\obs-deps-2026-07-15-x64"

# Without this the host test exe exits with code 53 and prints nothing, which looks
# just like a harness failure.
$env:PATH = "$deps\bin;$env:PATH"

$failed = @()

function Invoke-Suite($name, $block) {
    Write-Host "== $name" -ForegroundColor Cyan
    $out = & $block 2>&1
    # The count and not the last line: Catch2 ends with a blank line and node with a
    # duration, so the last thing they said does not tell how much ran.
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
    # The prefix is part of the configuration: without it the FFmpeg pieces are left
    # out of the test target and the suite passes without having looked at them.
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
        # By ": error" and never by the last line: a build that failed halfway ends
        # just as happily, and what gets measured afterwards is the old binary.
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
    # The glob and not the directory: node --test fails on the directory.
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
    Write-Host ("`n{0} suite(s) failed: {1}" -f $failed.Count, ($failed -join ", ")) -ForegroundColor Red
    exit 1
}
Write-Host "`nall suites passed" -ForegroundColor Green
exit 0
