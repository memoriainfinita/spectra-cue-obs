; Windows installer for the OBS plugin. Built by tools\package_plugin.ps1 from the
; same staging folder the zip is made of, so both carry exactly the same tree.
; Expects /DStaging, /DOutDir, /DStamp and /DAppVersion on the ISCC command line.

#ifndef Staging
  #error Staging not defined: run tools\package_plugin.ps1
#endif

#define AppGuid "5F54EADB-3DB4-4864-B700-0B46ED7C16AA"

[Setup]
AppId={{{#AppGuid}}
AppName=Spectra for OBS
; The package date tells two builds of the same version apart.
AppVersion={#AppVersion} ({#Stamp})
UninstallDisplayName=Spectra for OBS
; The third-party location every OBS install scans (installer, portable, Steam).
DefaultDirName={commonappdata}\obs-studio\plugins\spectra-obs
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; OBS holds the dll open while running; Restart Manager asks to close it.
CloseApplications=yes
RestartApplications=no
UsedUserAreasWarning=no
OutputDir={#OutDir}
OutputBaseFilename=spectra-obs-setup-{#Stamp}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
InfoBeforeFile=installer-info.txt

[InstallDelete]
; An update replaces the folder instead of merging into it (see INSTALL.txt).
Type: filesandordirs; Name: "{app}\*"

[UninstallDelete]
; Setup only removes folders it created; an earlier manual install leaves this one
; behind empty otherwise.
Type: dirifempty; Name: "{app}"

[Files]
Source: "{#Staging}\spectra-obs\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion
; Shows get edited and saved: they live outside the plugin folder, an existing
; file is never overwritten, and uninstalling leaves them.
Source: "{#Staging}\example-shows\*"; DestDir: "{userdocs}\Spectra\example-shows"; Flags: recursesubdirs onlyifdoesntexist uninsneveruninstall

[Messages]
FinishedLabel=Start OBS. The panel opens from the Tools menu.%n%nExample shows were copied to Documents\Spectra\example-shows. Open 01-tour.spectra from the panel and press GO from the top.

[Code]
// The plugin links FFmpeg 8, which OBS ships from 32.1.1 on. OBS updates often
// and a newer version is not necessarily incompatible, so this only warns.
const
  MinMajor = 32; MinMinor = 1; MinPatch = 1;

function ObsVersion(var Ver: String; var TooOld: Boolean): Boolean;
var
  Path: String;
  MS, LS: Cardinal;
begin
  Result := False;
  if not RegQueryStringValue(HKLM, 'SOFTWARE\OBS Studio', '', Path) then Exit;
  if not GetVersionNumbers(AddBackslash(Path) + 'bin\64bit\obs64.exe', MS, LS) then Exit;
  Ver := Format('%d.%d.%d', [MS shr 16, MS and $FFFF, LS shr 16]);
  TooOld := (MS < ((MinMajor shl 16) or MinMinor)) or
            ((MS = ((MinMajor shl 16) or MinMinor)) and ((LS shr 16) < MinPatch));
  Result := True;
end;

// OBS loads every bin\64bit\*.dll under plugins\, so a renamed copy loads as a
// second plugin: two docks sharing an id, which hangs OBS.
function OtherCopies: String;
var
  FR: TFindRec;
  Base: String;
begin
  Result := '';
  Base := ExpandConstant('{commonappdata}\obs-studio\plugins\');
  if FindFirst(Base + '*', FR) then
  try
    repeat
      if ((FR.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0) and
         (FR.Name <> '.') and (FR.Name <> '..') and
         (CompareText(FR.Name, 'spectra-obs') <> 0) and
         FileExists(Base + FR.Name + '\bin\64bit\spectra-obs.dll') then
        Result := Result + #13#10 + '  ' + Base + FR.Name;
    until not FindNext(FR);
  finally
    FindClose(FR);
  end;
end;

function InitializeSetup: Boolean;
var
  Ver, Copies, Old: String;
  TooOld: Boolean;
begin
  Result := True;
  if RegQueryStringValue(HKLM64, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{' + '{#AppGuid}' + '}_is1',
       'DisplayVersion', Old) then
    if SuppressibleMsgBox('Spectra for OBS ' + Old + ' is installed and will be replaced by {#AppVersion} ({#Stamp}).',
         mbInformation, MB_OKCANCEL, IDOK) = IDCANCEL then
    begin
      Result := False;
      Exit;
    end;

  if not ObsVersion(Ver, TooOld) then
    SuppressibleMsgBox('OBS Studio was not found in the registry. The plugin needs OBS 32.1.1 or newer; on an older OBS it fails to load with "LoadLibrary failed ... (126)" in the OBS log.',
      mbInformation, MB_OK, IDOK)
  else if TooOld then
    SuppressibleMsgBox('This computer has OBS ' + Ver + '. The plugin needs OBS 32.1.1 or newer and will probably not load until OBS is updated.',
      mbInformation, MB_OK, IDOK);

  // A stray Enter should cancel here, not install into a setup that hangs OBS.
  Copies := OtherCopies;
  if Copies <> '' then
    Result := SuppressibleMsgBox('Another copy of the plugin is installed:' + Copies + #13#10#13#10 +
      'OBS loads both, and two copies hang OBS. Remove that folder before starting OBS.' + #13#10#13#10 + 'Continue installing?',
      mbError, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES;
end;
