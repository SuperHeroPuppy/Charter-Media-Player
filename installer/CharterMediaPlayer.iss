; Call To ORDER installer. Keep AppId and install path stable for later updates.
#ifndef CharterBinary
  #define CharterBinary "..\.build-stage\CharterMediaPlayer.exe"
#endif
#define CharterCamera "..\.build-stage\CharterStreamerCamera.dll"
#define CharterMetadata "..\release.json"
#define ProgramHash GetSHA256OfFile(CharterBinary)
#define CameraHash GetSHA256OfFile(CharterCamera)
#define MetadataHash GetSHA256OfFile(CharterMetadata)
#define CameraDir "camera\" + CameraHash
#define CameraSettingsKey "Software\SuperNetwork\CharterMediaPlayer"
#define CameraServerKey "Software\Classes\CLSID\{E63FE79F-F400-4120-B2D1-E282BB60418B}\InprocServer32"

[Setup]
AppId={{CBBD77EA-6212-49EE-9433-97257FC637CF}
AppName=Charter Media Player
AppVersion=1.1.0
AppVerName=Charter Media Player 1.1.0 - Call To ORDER
AppPublisher=Super's Network
DefaultDirName={localappdata}\Programs\Charter Media Player
DefaultGroupName=Charter Media Player
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
UsePreviousAppDir=yes
OutputDir=..\build
OutputBaseFilename=CharterMediaPlayer-1.1.0-Setup
SetupIconFile=..\assets\CharterMediaPlayer.ico
UninstallDisplayIcon={app}\CharterMediaPlayer.exe
Compression=lzma2
SolidCompression=no
WizardStyle=modern
CloseApplications=no
VersionInfoVersion=1.1.0.1036
VersionInfoDescription=Charter Media Player - Call To ORDER installer

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
Source: "{#CharterBinary}"; DestDir: "{app}"; DestName: "CharterMediaPlayer.exe"; Flags: ignoreversion; Check: InstallProgram
Source: "{#CharterCamera}"; DestDir: "{app}\{#CameraDir}"; Flags: ignoreversion uninsrestartdelete; Check: InstallCamera
Source: "{#CharterMetadata}"; DestDir: "{app}"; Flags: ignoreversion; Check: InstallMetadata

[Registry]
Root: HKCU; Subkey: "{#CameraSettingsKey}"; ValueType: string; ValueName: "CameraVersion"; ValueData: "{#CameraHash}"; Flags: uninsdeletevalue uninsdeletekeyifempty; Check: SetCameraVersion

[InstallDelete]
; Remove the retired utility when repairing or updating an older installation.
Type: files; Name: "{app}\EasyShareTool.exe"; Check: InstallOrRepair

[Icons]
Name: "{autoprograms}\Charter Media Player"; Filename: "{app}\CharterMediaPlayer.exe"; Check: InstallOrRepair
Name: "{autodesktop}\Charter Media Player"; Filename: "{app}\CharterMediaPlayer.exe"; Tasks: desktopicon; Check: InstallOrRepair

[Run]
Filename: "{app}\CharterMediaPlayer.exe"; Parameters: "--register"; Flags: runhidden waituntilterminated; Check: InstallOrRepair
Filename: "{app}\CharterMediaPlayer.exe"; Description: "Launch Charter Media Player"; Flags: nowait postinstall skipifsilent; Check: CharterCanLaunch

[UninstallRun]
Filename: "{app}\CharterMediaPlayer.exe"; Parameters: "--unregister"; Flags: runhidden waituntilterminated; RunOnceId: "UnregisterCharterMedia"

[Code]
const
  UpdateOption = 0;
  RepairOption = 1;
  UninstallOption = 2;
  CharterMutexes = 'Local\SuperNetwork.CharterMediaPlayer.SingleInstance,Local\SuperNetwork.CharterMediaPlayer.Running';

var
  MaintenancePage: TInputOptionWizardPage;
  UninstallExecutable: String;
  ExistingInstall: Boolean;
  MaintenanceUninstalled: Boolean;
  CopyProgram, CopyCamera, CopyMetadata: Boolean;

function FindInstalledUninstaller: Boolean;
var
  Command: String;
begin
  Result := RegQueryStringValue(HKCU,
    'Software\Microsoft\Windows\CurrentVersion\Uninstall\{CBBD77EA-6212-49EE-9433-97257FC637CF}_is1',
    'UninstallString', Command);
  if Result then
  begin
    UninstallExecutable := RemoveQuotes(Command);
    Result := FileExists(UninstallExecutable);
  end;
end;

procedure InitializeWizard;
begin
  ExistingInstall := FindInstalledUninstaller;
  if not WizardSilent and ExistingInstall then
  begin
    MaintenancePage := CreateInputOptionPage(wpWelcome,
      'Charter Media Player is already installed',
      'Choose what you would like to do.',
      'Update replaces changed files. Repair reinstalls Charter. Uninstall keeps your media library.',
      True, False);
    MaintenancePage.Add('&Update Charter Media Player');
    MaintenancePage.Add('&Repair Charter Media Player');
    MaintenancePage.Add('&Uninstall Charter Media Player');
    MaintenancePage.SelectedValueIndex := UpdateOption;
  end;
end;

function InstallOrRepair: Boolean;
begin
  Result := not ExistingInstall;
  if MaintenancePage <> nil then
    Result := MaintenancePage.SelectedValueIndex = RepairOption;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := ExistingInstall and not InstallOrRepair and
    ((PageID = wpSelectDir) or (PageID = wpSelectTasks));
end;

function FileDiffers(const Path, ExpectedHash: String): Boolean;
begin
  Result := True;
  if FileExists(Path) then
    try
      Result := CompareText(GetSHA256OfFile(Path), ExpectedHash) <> 0;
    except
      Log('Could not read the installed file for comparison: ' + Path);
    end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CopyProgram := InstallOrRepair or
    FileDiffers(ExpandConstant('{app}\CharterMediaPlayer.exe'), '{#ProgramHash}');
  CopyCamera := FileDiffers(
    ExpandConstant('{app}\{#CameraDir}\CharterStreamerCamera.dll'), '{#CameraHash}');
  CopyMetadata := InstallOrRepair or
    FileDiffers(ExpandConstant('{app}\release.json'), '{#MetadataHash}');
  Log(Format('Charter files to install: program=%d, camera=%d, metadata=%d', [Ord(CopyProgram), Ord(CopyCamera), Ord(CopyMetadata)]));
  Result := '';
  if CopyProgram and CheckForMutexes(CharterMutexes) then
    Result := 'Quit Charter Media Player from the system tray before continuing. You can leave OBS and Discord open.';
end;

function InstallProgram: Boolean;
begin
  Result := CopyProgram;
end;

function InstallCamera: Boolean;
begin
  Result := CopyCamera;
end;

function InstallMetadata: Boolean;
begin
  Result := CopyMetadata;
end;

function SetCameraVersion: Boolean;
var
  CurrentVersion: String;
begin
  Result := False;
  if CopyCamera and FileDiffers(
    ExpandConstant('{app}\{#CameraDir}\CharterStreamerCamera.dll'), '{#CameraHash}') then exit;
  Result := not RegQueryStringValue(HKCU, '{#CameraSettingsKey}', 'CameraVersion', CurrentVersion);
  if not Result then
    Result := CompareText(CurrentVersion, '{#CameraHash}') <> 0;
end;

function CharterCanLaunch: Boolean;
begin
  Result := not CheckForMutexes(CharterMutexes);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  AppDir, RegisteredServer, NewServer: String;
begin
  if (CurStep <> ssPostInstall) or not IsWin64 then exit;
  NewServer := ExpandConstant('{app}\{#CameraDir}\CharterStreamerCamera.dll');
  if not RegQueryStringValue(HKCU64, '{#CameraServerKey}', '', RegisteredServer) then exit;
  if CompareText(RegisteredServer, NewServer) = 0 then exit;
  AppDir := AddBackslash(ExpandConstant('{app}'));
  { Keep the same camera registration and switch its DLL for future clients.
    Existing clients can finish using the old copy. }
  if (CompareText(ExtractFileName(RegisteredServer), 'CharterStreamerCamera.dll') = 0) and
     ((CompareText(ExtractFileDir(RegisteredServer), RemoveBackslashUnlessRoot(AppDir)) = 0) or
       (CompareText(Copy(RegisteredServer, 1, Length(AppDir) + 7), AppDir + 'camera\') = 0)) and
     not FileDiffers(NewServer, '{#CameraHash}') then
    if not RegWriteStringValue(HKCU64, '{#CameraServerKey}', '', NewServer) then
      Log('Could not refresh the registered Charter camera library.');
end;

function InitializeUninstall: Boolean;
begin
  Result := not CheckForMutexes(CharterMutexes);
  if not Result then
    SuppressibleMsgBox('Quit Charter Media Player from the system tray before uninstalling.',
      mbError, MB_OK, IDOK);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  ExitCode: Integer;
begin
  Result := True;
  if (MaintenancePage <> nil) and (CurPageID = MaintenancePage.ID) and
     (MaintenancePage.SelectedValueIndex = UninstallOption) then
  begin
    if not Exec(UninstallExecutable, '', '', SW_SHOW,
      ewWaitUntilTerminated, ExitCode) or (ExitCode <> 0) then
    begin
      MsgBox('Charter could not be uninstalled. Close all Charter windows and try again.',
        mbError, MB_OK);
      Result := False;
      Exit;
    end;
    MaintenanceUninstalled := True;
    WizardForm.Close;
    Result := False;
  end;
end;

procedure CancelButtonClick(CurPageID: Integer; var Cancel, Confirm: Boolean);
begin
  if MaintenanceUninstalled then Confirm := False;
end;
