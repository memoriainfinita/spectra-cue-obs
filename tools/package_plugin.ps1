# Packages the OBS plugin for installation on another machine.
#
# Output: one folder per build, dist\<date>\, holding spectra-cue-obs-<date>\, the
# same tree zipped beside it, and spectra-cue-obs-setup-<date>.exe built from it by
# tools\installer.iss when Inno Setup is installed. The zip and the installer are what travel to another
# machine; the folder installs from here without unpacking. All hold the
# minimal tree the code actually
# looks for: the dll, data\ui (bridge_server.cpp:366), data\shaders\corner_pin.effect
# (real_obs_backend.cpp:241), data\locale (OBS_MODULE_USE_DEFAULT_LOCALE) and the
# licenses, inside data\ because it is the one folder every kind of install gets.
# The audio/, image/ and video/ fixtures under host\data are development material
# and stay out.
#
# The dll is there twice. spectra-cue-obs\spectra-cue-obs.dll is the layout OBS 33
# loads; spectra-cue-obs\bin\64bit\ is the only one OBS 32 reads
# (frontend/widgets/OBSBasic.cpp in 32.2.2), and OBS 33 skips it once the first
# one has loaded ("Skipping legacy plugin ... already loaded from"). Both read the
# same data\.

$ErrorActionPreference = "Stop"

$repo = Split-Path -Parent $PSScriptRoot
$dll = Join-Path $repo "host\build-plugin\RelWithDebInfo\spectra-cue-obs.dll"

if (-not (Test-Path $dll)) {
    Write-Error "No dll at $dll. Build it first: cmake --build host/build-plugin --config RelWithDebInfo --target spectra-cue-obs"
}

# A dll older than the sources is a stale binary, and a stale binary lies the same
# way on another machine as it does here.
$dllTime = (Get-Item $dll).LastWriteTime
$newestSrc = Get-ChildItem -Path (Join-Path $repo "core"), (Join-Path $repo "host") `
    -Include *.cpp, *.h -Recurse -File |
    # tests/ never enters the dll (host/CMakeLists.txt:201 lists src/, include/,
    # third_party/rtmidi and spectra-core), so a test edit is not a stale binary.
    Where-Object { $_.FullName -notmatch '\\build' -and $_.FullName -notmatch '\\tests\\' } |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1

if ($newestSrc -and $newestSrc.LastWriteTime -gt $dllTime) {
    Write-Error ("dll is older than the sources: {0} vs {1} ({2}). Rebuild before packaging." -f `
        $dllTime.ToString("yyyy-MM-dd HH:mm"), $newestSrc.LastWriteTime.ToString("yyyy-MM-dd HH:mm"), $newestSrc.Name)
}

$cmake = Get-Content (Join-Path $repo "host\CMakeLists.txt") -Raw
if ($cmake -notmatch 'project\(spectra-host VERSION (\d+\.\d+\.\d+)') {
    Write-Error "No project VERSION in host\CMakeLists.txt"
}
$version = $Matches[1]

# The dll carries its own copy of the version, the one OBS logs. A build right
# after changing it can reuse the old object, and then only that copy is wrong.
$text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($dll))
if (-not $text.Contains("`0$version`0")) {
    Write-Error "The dll does not say version $version. Rebuild it with --clean-first before packaging"
}

$stamp = Get-Date -Format "yyyy-MM-dd"
$dist = Join-Path $repo "dist"
New-Item -ItemType Directory -Force -Path $dist | Out-Null

# Everything one build produces goes in one folder, so a folder, its zip and its
# installer are never told apart by their timestamps. A previous build of the same
# day is renamed whole, never overwritten: nothing this script produces is deleted
# for you.
$out = Join-Path $dist $stamp
if (Test-Path $out) {
    $prev = "$stamp-prev-" + (Get-Date -Format "HHmmss")
    Rename-Item $out $prev
    Write-Host "previous build kept: $(Join-Path $dist $prev)"
}
$staging = Join-Path $out "spectra-cue-obs-$stamp"
New-Item -ItemType Directory -Force -Path $staging | Out-Null

$root = Join-Path $staging "spectra-cue-obs"
New-Item -ItemType Directory -Force -Path (Join-Path $root "bin\64bit") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $root "data\shaders") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $root "data\locale") | Out-Null

Copy-Item $dll $root
Copy-Item $dll (Join-Path $root "bin\64bit")
Copy-Item (Join-Path $repo "host\data\shaders\corner_pin.effect") (Join-Path $root "data\shaders")
Copy-Item (Join-Path $repo "host\data\locale\*.ini") (Join-Path $root "data\locale")
Copy-Item (Join-Path $repo "LICENSE") (Join-Path $root "data\LICENSE.txt")
Copy-Item (Join-Path $repo "THIRD_PARTY_NOTICES.md") (Join-Path $root "data")

# What the OBS 33 Plugin Manager shows. It reads <data>\manifest.json
# (libobs/obs-module.c:101 in 33.0.3), a file no OBS doc or the plugin template
# describes; without it name and version are blank. display_name is required
# once the file exists: an empty one wins over obs_module_name (obs-module.c:270).
$manifest = [ordered]@{
    display_name = "Spectra Cue"
    id           = "spectra-cue-obs"
    version      = $version
    description  = "Cue-based show control for OBS Studio: audio, video, image and control cues."
    urls         = [ordered]@{
        repository = "https://github.com/memoriainfinita/spectra-cue-obs"
        website    = "https://github.com/memoriainfinita/spectra-cue-obs#readme"
        support    = "https://github.com/memoriainfinita/spectra-cue-obs/issues"
    }
} | ConvertTo-Json
# Without a BOM: it is read by OBS's JSON parser, not by PowerShell.
[IO.File]::WriteAllText((Join-Path $root "data\manifest.json"), $manifest, (New-Object Text.UTF8Encoding($false)))

# The panel, minus the Node suite that never reaches a browser.
$uiSrc = Join-Path $repo "host\data\ui"
Copy-Item $uiSrc (Join-Path $root "data\ui") -Recurse
Get-ChildItem -Path (Join-Path $root "data\ui") -Filter *.test.mjs -Recurse -File | Remove-Item -Force

# The example shows travel beside the plugin folder, not inside it: a show gets
# edited and saved, and it would not survive the next update under the plugin's
# own data dir. Their targets are relative (media/...), so the folder works from
# wherever the tester drops it.
$showsSrc = Join-Path $repo "examples\shows"
$showsDst = Join-Path $staging "example-shows"
Copy-Item $showsSrc $showsDst -Recurse
Get-ChildItem -Path $showsDst -Include *.bak, *.autosave -Recurse -File | Remove-Item -Force

$install = @'
Spectra Cue for OBS Studio (spectra-cue-obs)

If you have the earlier copy installed as spectra-obs, delete that folder (and, in a
portable OBS, obs-plugins\64bit\spectra-obs.dll and data\obs-plugins\spectra-obs):
OBS would load it as a second plugin beside this one.

Requires OBS Studio 32.1.1 or newer. The plugin links FFmpeg 8 (avformat-62,
avutil-60, swresample-6, avcodec-62), which OBS ships from that version on. On an
older OBS it fails to load with "LoadLibrary failed ... (126)" and no other hint.

Install:
  1. Close OBS.
  2. Copy the spectra-cue-obs folder from this package into
     C:\ProgramData\obs-studio\plugins\
     so that the dll ends up at
     C:\ProgramData\obs-studio\plugins\spectra-cue-obs\spectra-cue-obs.dll
  3. Start OBS. If the panel is not on screen, open it from the Docks menu:
     Docks > Spectra Cue.

The folder holds the dll twice on purpose. OBS 33 and newer load
spectra-cue-obs.dll; OBS 32 only reads bin\64bit\spectra-cue-obs.dll. OBS 33
skips the second copy once the first has loaded, so the plugin never loads twice
and the OBS 33 Plugin Manager does not mark it Legacy.

Updating: replace the folder, do not keep the old one renamed beside it. OBS does
not identify a plugin by folder name -- it walks every subfolder of plugins\ and
loads the dll it finds in each, so a renamed copy loads as a second plugin.
That means two hosts in one process, two bridges (the second one pushed onto an
ephemeral port) and two docks sharing an id, which hangs OBS. Move the old copy
out of plugins\ entirely.

That plugins folder is the third-party location scanned by an OBS installed with
its installer or from Steam. A portable OBS does not read it.

Portable OBS: it only loads plugins from its own folder. With OBS closed, copy
  for OBS 33 and newer:
    spectra-cue-obs\spectra-cue-obs.dll  into  <OBS folder>\plugins\spectra-cue-obs\
    spectra-cue-obs\data                 as    <OBS folder>\plugins\spectra-cue-obs\data
  for OBS 32 (also harmless on 33, which skips it):
    spectra-cue-obs\bin\64bit\spectra-cue-obs.dll  into  <OBS folder>\obs-plugins\64bit\
    spectra-cue-obs\data                       as    <OBS folder>\data\obs-plugins\spectra-cue-obs
Copying both keeps the plugin working if that OBS is later updated from 32 to 33.
To update, replace them; to uninstall, delete them.

Uninstall: delete the spectra-cue-obs folder.

License: GPL-3.0, in spectra-cue-obs\data\LICENSE.txt. The third-party work it
includes is listed in spectra-cue-obs\data\THIRD_PARTY_NOTICES.md.

First run:
  1. Copy the example-shows folder from this package anywhere you can write to
     -- Documents is fine. Not into the plugin folder: shows get edited and
     saved, and that folder is replaced on the next update.
  2. In the panel, press Open and pick example-shows\01-tour.spectra
     (in Spanish, example-shows\01-recorrido.spectra)
  3. Press GO from the top and work down. Every cue is named after what it does
     and what you should see or hear, and the whole show runs with nothing but
     OBS installed.

  02-integrations.spectra is separate on purpose: its cues talk to something
  else (OSC, HTTP, MIDI, an OBS scene) and do nothing visible without it. See
  example-shows\README.md for what each one needs.

  The media paths inside a show are relative to the show file, so the folder
  works from wherever you put it, and moving it later is fine.
'@
Set-Content -Path (Join-Path $staging "INSTALL.txt") -Value $install -Encoding UTF8

# The zip is what gets sent; the folder stays for installing from here.
$zip = "$staging.zip"
Compress-Archive -Path $staging -DestinationPath $zip

# The installer is optional: without Inno Setup the zip is still the whole package.
$iscc = @(
    (Get-Command iscc -ErrorAction SilentlyContinue).Source,
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1

$setup = Join-Path $out "spectra-cue-obs-setup-$stamp.exe"
if ($iscc) {
    & $iscc /Q "/DStaging=$staging" "/DOutDir=$out" "/DStamp=$stamp" "/DAppVersion=$version" `
        (Join-Path $PSScriptRoot "installer.iss")
    if ($LASTEXITCODE -ne 0) { Write-Error "ISCC failed with exit code $LASTEXITCODE" }
} else {
    Write-Host "Inno Setup not found, zip only: winget install JRSoftware.InnoSetup"
}

$items = Get-ChildItem -Path $staging -Recurse -File
$size = [math]::Round(($items | Measure-Object -Property Length -Sum).Sum / 1MB, 2)
$zipSize = [math]::Round((Get-Item $zip).Length / 1MB, 2)
Write-Host "$staging"
Write-Host "$zip ($zipSize MB)"
if (Test-Path $setup) { Write-Host "$setup ($([math]::Round((Get-Item $setup).Length / 1MB, 2)) MB)" }
Write-Host "$($items.Count) files, $size MB, dll built $($dllTime.ToString('yyyy-MM-dd HH:mm'))"
