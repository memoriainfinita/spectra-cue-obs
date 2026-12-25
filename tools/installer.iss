; Windows installer for the OBS plugin. Built by tools\package_plugin.ps1 from the
; same staging folder the zip is made of, so both carry exactly the same tree.
; Expects /DStaging, /DOutDir, /DStamp and /DAppVersion on the ISCC command line.
;
; Two targets, each written in both plugin layouts: OBS 33's (<name>.dll next to
; data\) and the one OBS 32 reads, which OBS 33 skips once the first has loaded
; ("Skipping legacy plugin ... already loaded from").
;   installed OBS (installer or Steam): C:\ProgramData\obs-studio\plugins\spectra-cue-obs\
;     with spectra-cue-obs.dll, bin\64bit\spectra-cue-obs.dll and one data\ shared by
;     both, and an uninstall entry
;   portable OBS: <OBS>\plugins\spectra-cue-obs\ with the dll and data\, plus
;     <OBS>\obs-plugins\64bit\spectra-cue-obs.dll and <OBS>\data\obs-plugins\spectra-cue-obs\,
;     and nothing registered in Windows: a portable OBS moves and disappears
;     without telling anyone, and an entry would outlive it. Both layouts are
;     written whatever its version, so updating that OBS from 32 to 33 keeps working
; Installed and portable coexist without loading twice: a portable OBS never reads
; ProgramData (frontend/widgets/OBSBasic.cpp, AddExtraModulePaths returns early in
; portable mode, 32.1.1 to 32.2.2; the OBS 33 knowledge base says the same).

#ifndef Staging
  #error Staging not defined: run tools\package_plugin.ps1
#endif

#define AppGuid "5F54EADB-3DB4-4864-B700-0B46ED7C16AA"

[Setup]
AppId={{{#AppGuid}}
AppName=Spectra Cue for OBS
; The package date tells two builds of the same version apart.
AppVersion={#AppVersion} ({#Stamp})
UninstallDisplayName=Spectra Cue for OBS
Uninstallable=not IsPortable
; {app} is set by the code once the target is chosen; this is only its start value.
DefaultDirName={commonappdata}\obs-studio\plugins\spectra-cue-obs
DisableDirPage=yes
UsePreviousAppDir=no
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; OBS holds the dll open while running; Restart Manager asks to close it.
CloseApplications=yes
RestartApplications=no
UsedUserAreasWarning=no
OutputDir={#OutDir}
OutputBaseFilename=spectra-cue-obs-setup-{#Stamp}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
; The language of Windows decides; any other one gets asked. /LANG=en or /LANG=es forces it.
ShowLanguageDialog=auto

; This file and installer-info.es.txt carry a BOM so that the accents are read as UTF-8.
[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"; InfoBeforeFile: "installer-info.txt"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"; InfoBeforeFile: "installer-info.es.txt"

[InstallDelete]
; An update replaces the folder instead of merging into it (see INSTALL.txt).
Type: filesandordirs; Name: "{app}\*"
; The plugin was called spectra-obs until the rename to spectra-cue-obs. OBS loads
; every bin\64bit\*.dll it finds, so the old copy would load as a second plugin
; beside the new one (see INSTALL.txt); it is removed here, not left to a warning.
Type: filesandordirs; Name: "{commonappdata}\obs-studio\plugins\spectra-obs"; Check: not IsPortable
Type: files; Name: "{code:PortableDllDir}\spectra-obs.dll"; Check: IsPortable
Type: filesandordirs; Name: "{code:PortableLegacyDataDir}"; Check: IsPortable
; {app} is the new-layout folder in a portable OBS; the OBS 32 data folder beside
; it is replaced the same way.
Type: filesandordirs; Name: "{code:PortableObs32DataDir}\*"; Check: IsPortable

[UninstallDelete]
; Setup only removes folders it created; an earlier manual install leaves this one
; behind empty otherwise.
Type: dirifempty; Name: "{app}"

[Files]
Source: "{#Staging}\spectra-cue-obs\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion; Check: not IsPortable
; Portable, OBS 33 layout.
Source: "{#Staging}\spectra-cue-obs\spectra-cue-obs.dll"; DestDir: "{app}"; Flags: ignoreversion; Check: IsPortable
Source: "{#Staging}\spectra-cue-obs\data\*"; DestDir: "{app}\data"; Flags: recursesubdirs ignoreversion; Check: IsPortable
; Portable, OBS 32 layout.
Source: "{#Staging}\spectra-cue-obs\bin\64bit\spectra-cue-obs.dll"; DestDir: "{code:PortableDllDir}"; Flags: ignoreversion; Check: IsPortable
Source: "{#Staging}\spectra-cue-obs\data\*"; DestDir: "{code:PortableObs32DataDir}"; Flags: recursesubdirs ignoreversion; Check: IsPortable
; Shows get edited and saved: they live outside the plugin folder, an existing
; file is never overwritten, and uninstalling leaves them.
Source: "{#Staging}\example-shows\*"; DestDir: "{userdocs}\Spectra\example-shows"; Flags: recursesubdirs onlyifdoesntexist uninsneveruninstall

; NoIcons is the one shown: this setup creates no shortcuts.
[Messages]
en.FinishedLabelNoIcons=Start OBS. If the panel is not on screen, open it from the Docks menu: Docks > Spectra Cue.%n%nExample shows were copied to Documents\Spectra\example-shows. Open 01-tour.spectra (01-recorrido.spectra in Spanish) from the panel and press GO from the top.
es.FinishedLabelNoIcons=Abra OBS. Si el panel no está a la vista, ábralo en el menú Paneles: Paneles > Spectra Cue.%n%nLos shows de ejemplo se han copiado en Documentos\Spectra\example-shows. Abra 01-recorrido.spectra desde el panel y pulse GO desde el principio.

; %1 and the rest are filled in by FmtMessage; %n is a line break.
[CustomMessages]
en.WhichTitle=Which OBS?
es.WhichTitle=¿Qué OBS?
en.WhichSubtitle=Choose the OBS Studio this plugin is for.
es.WhichSubtitle=Elija el OBS Studio al que va destinado el plugin.
en.WhichText=An OBS installed with its installer or from Steam loads plugins from C:\ProgramData\obs-studio\plugins. A portable OBS only loads plugins from its own folder.
es.WhichText=Un OBS instalado con su instalador o desde Steam carga los plugins de C:\ProgramData\obs-studio\plugins. Un OBS portable solo carga los de su propia carpeta.
en.InstalledAt=Installed OBS: %1
es.InstalledAt=OBS instalado: %1
en.InstalledNotFound=Installed OBS (installer or Steam) - not found on this computer
es.InstalledNotFound=OBS instalado (con su instalador o Steam) - no encontrado en este equipo
en.PortableOption=Portable OBS - its folder is chosen on the next page
es.PortableOption=OBS portable - su carpeta se elige en la página siguiente
en.PortableTitle=Portable OBS
es.PortableTitle=OBS portable
en.PortableSubtitle=Where is the portable OBS?
es.PortableSubtitle=¿Dónde está el OBS portable?
en.PortableText=Choose the folder that holds bin and data.
es.PortableText=Elija la carpeta que contiene bin y data.
en.NoObsThere=No bin\64bit\obs64.exe in%n  %1%n%nChoose the folder that holds bin and data.
es.NoObsThere=No hay ningún bin\64bit\obs64.exe en%n  %1%n%nElija la carpeta que contiene bin y data.
en.NoPortableMark=This OBS has no portable_mode.txt next to bin. Started without --portable it runs as an installed OBS, reads C:\ProgramData\obs-studio\plugins, and this copy is not the one it loads.%n%nInstall here anyway?
es.NoPortableMark=Este OBS no tiene portable_mode.txt junto a bin. Si se abre sin --portable funciona como un OBS instalado, lee C:\ProgramData\obs-studio\plugins y no carga esta copia.%n%n¿Instalar aquí de todos modos?
en.VersionUnknown=The version of this OBS could not be read. The plugin needs OBS 32.1.1 or newer; on an older OBS it fails to load with "LoadLibrary failed ... (126)" in the OBS log.
es.VersionUnknown=No se ha podido leer la versión de este OBS. El plugin necesita OBS 32.1.1 o posterior; en uno anterior no se carga, y el registro de OBS dice "LoadLibrary failed ... (126)".
en.VersionOld=This OBS is %1. The plugin needs OBS 32.1.1 or newer and will probably not load until OBS is updated.
es.VersionOld=Este OBS es el %1. El plugin necesita OBS 32.1.1 o posterior, y probablemente no se cargará hasta que se actualice OBS.
en.OtherCopy=Another copy of the plugin is installed:%1%n%nOBS loads both, and two copies hang OBS. Remove it before starting OBS.%n%nContinue installing?
es.OtherCopy=Hay otra copia del plugin instalada:%1%n%nOBS carga las dos, y con dos copias se cuelga. Quítela antes de abrir OBS.%n%n¿Continuar con la instalación?
en.Replaces=Spectra Cue for OBS %1 is installed and will be replaced by %2.
es.Replaces=Spectra Cue for OBS %1 está instalado y se sustituirá por la versión %2.
en.ReplacesPortable=This OBS already has Spectra. It will be replaced by %1.
es.ReplacesPortable=Este OBS ya tiene Spectra. Se sustituirá por la versión %1.
en.MemoPlugin=Plugin:
es.MemoPlugin=Plugin:
en.MemoShows=Example shows:
es.MemoShows=Shows de ejemplo:
en.MemoPortable=Nothing is registered in Windows for a portable OBS.%nTo remove the plugin, delete the three plugin paths above.
es.MemoPortable=Con un OBS portable no se registra nada en Windows.%nPara quitar el plugin, borre las tres rutas del plugin de arriba.
en.RemovePortable=To remove the plugin from this portable OBS, delete the folders%n%1%n%2%nand the file%n%3
es.RemovePortable=Para quitar el plugin de este OBS portable, borre las carpetas%n%1%n%2%ny el archivo%n%3

[Code]
// The plugin links FFmpeg 8, which OBS ships from 32.1.1 on. OBS updates often
// and a newer version is not necessarily incompatible, so this only warns.
const
  MinMajor = 32; MinMinor = 1; MinPatch = 1;

var
  TargetPage: TInputOptionWizardPage;
  PortablePage: TInputDirWizardPage;
  InstalledRoot: String;

function IsPortable: Boolean;
begin
  // Uninstallable may be asked for before the wizard exists.
  Result := (TargetPage <> nil) and (TargetPage.SelectedValueIndex = 1);
end;

function ObsRoot: String;
begin
  if IsPortable then
    Result := RemoveBackslashUnlessRoot(PortablePage.Values[0])
  else
    Result := InstalledRoot;
end;

function PluginDir: String;
begin
  if IsPortable then
    Result := AddBackslash(ObsRoot) + 'plugins\spectra-cue-obs'
  else
    Result := ExpandConstant('{commonappdata}\obs-studio\plugins\spectra-cue-obs');
end;

// The OBS 32 layout of a portable OBS (libobs/obs-windows.c in 32.2.2).
function PortableDllDir(Param: String): String;
begin
  Result := AddBackslash(ObsRoot) + 'obs-plugins\64bit';
end;

function PortableObs32DataDir(Param: String): String;
begin
  Result := AddBackslash(ObsRoot) + 'data\obs-plugins\spectra-cue-obs';
end;

function PortableLegacyDataDir(Param: String): String;
begin
  Result := AddBackslash(ObsRoot) + 'data\obs-plugins\spectra-obs';
end;

// Returns False when obs64.exe cannot be read; Ver is then empty.
function ObsVersion(Root: String; var Ver: String; var TooOld: Boolean): Boolean;
var
  MS, LS: Cardinal;
begin
  Result := False;
  Ver := '';
  if Root = '' then Exit;
  if not GetVersionNumbers(AddBackslash(Root) + 'bin\64bit\obs64.exe', MS, LS) then Exit;
  Ver := Format('%d.%d.%d', [MS shr 16, MS and $FFFF, LS shr 16]);
  TooOld := (MS < ((MinMajor shl 16) or MinMinor)) or
            ((MS = ((MinMajor shl 16) or MinMinor)) and ((LS shr 16) < MinPatch));
  Result := True;
end;

// An installed OBS loads the dll of every folder under ProgramData's plugins\ (in
// bin\64bit, and in OBS 33 also next to data\), and libobs' own obs-plugins\64bit
// as well, so a copy in any of them loads as a second plugin: two docks sharing
// an id, which hangs OBS.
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
         (CompareText(FR.Name, 'spectra-cue-obs') <> 0) and
         (FileExists(Base + FR.Name + '\bin\64bit\spectra-cue-obs.dll') or
          FileExists(Base + FR.Name + '\spectra-cue-obs.dll')) then
        Result := Result + #13#10 + '  ' + Base + FR.Name;
    until not FindNext(FR);
  finally
    FindClose(FR);
  end;
  if (InstalledRoot <> '') and
     FileExists(AddBackslash(InstalledRoot) + 'obs-plugins\64bit\spectra-cue-obs.dll') then
    Result := Result + #13#10 + '  ' + AddBackslash(InstalledRoot) + 'obs-plugins\64bit';
end;

// Warnings for the chosen target. False keeps the wizard on the current page.
function CheckTarget: Boolean;
var
  Ver, Copies, PrevVersion: String;
  TooOld: Boolean;
begin
  Result := True;

  if not ObsVersion(ObsRoot, Ver, TooOld) then
    SuppressibleMsgBox(CustomMessage('VersionUnknown'),
      mbInformation, MB_OK, IDOK)
  else if TooOld then
    SuppressibleMsgBox(FmtMessage(CustomMessage('VersionOld'), [Ver]),
      mbInformation, MB_OK, IDOK);

  if not IsPortable then
  begin
    // A stray Enter should cancel here, not install into a setup that hangs OBS.
    Copies := OtherCopies;
    if (Copies <> '') and (SuppressibleMsgBox(FmtMessage(CustomMessage('OtherCopy'), [Copies]),
         mbError, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDNO) then
    begin
      Result := False;
      Exit;
    end;
    if RegQueryStringValue(HKLM64, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{' + '{#AppGuid}' + '}_is1',
         'DisplayVersion', PrevVersion) then
      Result := SuppressibleMsgBox(FmtMessage(CustomMessage('Replaces'), [PrevVersion, '{#AppVersion} ({#Stamp})']),
        mbInformation, MB_OKCANCEL, IDOK) = IDOK;
  end
  // A portable copy leaves no record of its version, only its files.
  else if FileExists(PortableDllDir('') + '\spectra-cue-obs.dll') or
          FileExists(PluginDir + '\spectra-cue-obs.dll') then
    Result := SuppressibleMsgBox(FmtMessage(CustomMessage('ReplacesPortable'), ['{#AppVersion} ({#Stamp})']),
      mbInformation, MB_OKCANCEL, IDOK) = IDOK;

  if Result then
    WizardForm.DirEdit.Text := PluginDir;
end;

procedure InitializeWizard;
var
  InstalledLabel: String;
begin
  if not RegQueryStringValue(HKLM, 'SOFTWARE\OBS Studio', '', InstalledRoot) then
    InstalledRoot := '';
  InstalledRoot := RemoveBackslashUnlessRoot(InstalledRoot);

  if InstalledRoot <> '' then
    InstalledLabel := FmtMessage(CustomMessage('InstalledAt'), [InstalledRoot])
  else
    InstalledLabel := CustomMessage('InstalledNotFound');

  TargetPage := CreateInputOptionPage(wpInfoBefore, CustomMessage('WhichTitle'),
    CustomMessage('WhichSubtitle'), CustomMessage('WhichText'),
    True, False);
  TargetPage.Add(InstalledLabel);
  TargetPage.Add(CustomMessage('PortableOption'));
  TargetPage.SelectedValueIndex := 0;

  PortablePage := CreateInputDirPage(TargetPage.ID, CustomMessage('PortableTitle'),
    CustomMessage('PortableSubtitle'), CustomMessage('PortableText'), False, '');
  PortablePage.Add('');
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = PortablePage.ID) and not IsPortable;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Root: String;
begin
  Result := True;
  if (CurPageID = TargetPage.ID) and not IsPortable then
    Result := CheckTarget
  else if CurPageID = PortablePage.ID then
  begin
    Root := ObsRoot;
    if not FileExists(AddBackslash(Root) + 'bin\64bit\obs64.exe') then
    begin
      MsgBox(FmtMessage(CustomMessage('NoObsThere'), [Root]), mbError, MB_OK);
      Result := False;
      Exit;
    end;
    // The four markers OBS checks next to bin\ (frontend/obs-main.cpp); it can
    // also be started with --portable, so a missing marker only warns.
    if not (FileExists(AddBackslash(Root) + 'portable_mode') or
            FileExists(AddBackslash(Root) + 'obs_portable_mode') or
            FileExists(AddBackslash(Root) + 'portable_mode.txt') or
            FileExists(AddBackslash(Root) + 'obs_portable_mode.txt')) then
      if MsgBox(CustomMessage('NoPortableMark'), mbConfirmation, MB_YESNO) = IDNO then
      begin
        Result := False;
        Exit;
      end;
    Result := CheckTarget;
  end;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := CustomMessage('MemoPlugin') + NewLine;
  if IsPortable then
    Result := Result + Space + PluginDir + NewLine +
      Space + PortableDllDir('') + '\spectra-cue-obs.dll' + NewLine +
      Space + PortableObs32DataDir('') + NewLine
  else
    Result := Result + Space + PluginDir + NewLine;
  Result := Result + NewLine + CustomMessage('MemoShows') + NewLine +
    Space + ExpandConstant('{userdocs}\Spectra\example-shows') + NewLine;
  if IsPortable then
    Result := Result + NewLine + CustomMessage('MemoPortable') + NewLine;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and IsPortable then
  begin
    WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10#13#10 +
      FmtMessage(CustomMessage('RemovePortable'), [PluginDir,
        PortableObs32DataDir(''), PortableDllDir('') + '\spectra-cue-obs.dll']);
    // The label was sized for the text before this one.
    WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
  end;
end;
