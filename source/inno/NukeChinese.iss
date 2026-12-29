; Inno Setup is the sole supported installer. Runtime payload is allowlisted.
#ifndef PayloadInclude
  #error Build using source\build_inno.bat
#endif
#define ProductId "NukeChinese.Inno"
#define ProductName "Nuke 中文补丁"
#ifdef TestMode
  #define ProductId "NukeChinese.Inno.IsolatedTests"
  #define ProductName "Nuke Inno Isolated Tests"
#endif

[Setup]
AppId={code:InstallInstanceId}
UsePreviousLanguage=no
AppName={#ProductName}
UninstallDisplayName={#ProductName}{code:ShortcutSuffix}
AppVersion={#PackageVersion}
VersionInfoVersion={#PackageVersion}
VersionInfoProductVersion={#PackageVersion}
AppPublisher=神说要凑数
AppPublisherURL=https://space.bilibili.com/281243426
DefaultDirName={autopf}\Nuke17.1v2
AppendDefaultDirName=no
DisableDirPage=no
DirExistsWarning=no
DisableProgramGroupPage=yes
UsePreviousTasks=no
UninstallFilesDir={app}\ChineseLauncher\.inno
UninstallDisplayIcon={app}\ChineseLauncher\nuke.ico
OutputDir={#PackageOutput}
OutputBaseFilename=NukeChineseInstaller
SetupIconFile=..\..\icon\nuke.ico
SetupArchitecture=x64
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0
WizardStyle=modern light windows11
WizardSizePercent=110
WizardImageFile=
WizardSmallImageFile=
Compression=lzma2
SolidCompression=yes
CloseApplications=no
RestartApplications=no
RestartIfNeededByRun=no
ChangesAssociations=yes
SetupLogging=yes
UninstallLogging=no
#ifdef TestMode
PrivilegesRequired=lowest
#else
PrivilegesRequired=admin
#endif

[Languages]
Name: "chinesesimp"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[LangOptions]
DialogFontName=Microsoft YaHei UI
DialogFontSize=10

[Messages]
SelectDirLabel3=请选择 Nuke 15.0、15.1、15.2、16.0、16.1、17.0 或 17.1 的安装目录。补丁只写入其下的 ChineseLauncher 文件夹。
FinishedLabel=中文补丁已安装。三个模式的启动器均位于 ChineseLauncher 文件夹，也可使用 Nuke、NukeX、Nuke Studio 中文版快捷方式；勾选文件关联后，还可双击 .nk 合成工程打开。%n%n卸载会恢复仍由本补丁管理的文件关联，删除补丁文件，并保留您自行添加的词典。

[Tasks]
Name: "desktopicon"; Description: "创建三个模式的公共桌面快捷方式"
Name: "startmenuicon"; Description: "创建三个模式的开始菜单快捷方式（所有用户）"
Name: "fileassoc"; Description: "使用 Nuke 中文版打开 .nk 合成工程（当前用户）"



[Files]
Source: "{#SupportDll}"; DestDir: "{app}\ChineseLauncher\.inno"; DestName: "support.dll"; Flags: ignoreversion
#include PayloadInclude

#ifdef TestMode
  #define DesktopShortcutDir "{app}\ChineseLauncher\.inno"
  #define StartMenuShortcutDir "{app}\ChineseLauncher\.inno"
  #define DesktopShortcutPrefix "Test Desktop - "
  #define StartMenuShortcutPrefix "Test Start Menu - "
#else
  #define DesktopShortcutDir "{autodesktop}"
  #define StartMenuShortcutDir "{autoprograms}"
  #define DesktopShortcutPrefix ""
  #define StartMenuShortcutPrefix ""
#endif

[Icons]
Name: "{#DesktopShortcutDir}\{#DesktopShortcutPrefix}Nuke 中文版{code:ShortcutSuffix}"; Filename: "{app}\ChineseLauncher\NukeChineseLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\ChineseLauncher\nuke.ico"; IconIndex: 0; Tasks: desktopicon; Check: ShortcutSlotAvailable('{#DesktopShortcutDir}\{#DesktopShortcutPrefix}Nuke 中文版{code:ShortcutSuffix}.lnk')
Name: "{#DesktopShortcutDir}\{#DesktopShortcutPrefix}NukeX 中文版{code:ShortcutSuffix}"; Filename: "{app}\ChineseLauncher\NukeXChineseLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\ChineseLauncher\nuke.ico"; IconIndex: 0; Tasks: desktopicon; Check: ShortcutSlotAvailable('{#DesktopShortcutDir}\{#DesktopShortcutPrefix}NukeX 中文版{code:ShortcutSuffix}.lnk')
Name: "{#DesktopShortcutDir}\{#DesktopShortcutPrefix}Nuke Studio 中文版{code:ShortcutSuffix}"; Filename: "{app}\ChineseLauncher\NukeStudioChineseLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\ChineseLauncher\nuke.ico"; IconIndex: 0; Tasks: desktopicon; Check: ShortcutSlotAvailable('{#DesktopShortcutDir}\{#DesktopShortcutPrefix}Nuke Studio 中文版{code:ShortcutSuffix}.lnk')
Name: "{#StartMenuShortcutDir}\{#StartMenuShortcutPrefix}Nuke 中文版{code:ShortcutSuffix}"; Filename: "{app}\ChineseLauncher\NukeChineseLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\ChineseLauncher\nuke.ico"; IconIndex: 0; Tasks: startmenuicon; Check: ShortcutSlotAvailable('{#StartMenuShortcutDir}\{#StartMenuShortcutPrefix}Nuke 中文版{code:ShortcutSuffix}.lnk')
Name: "{#StartMenuShortcutDir}\{#StartMenuShortcutPrefix}NukeX 中文版{code:ShortcutSuffix}"; Filename: "{app}\ChineseLauncher\NukeXChineseLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\ChineseLauncher\nuke.ico"; IconIndex: 0; Tasks: startmenuicon; Check: ShortcutSlotAvailable('{#StartMenuShortcutDir}\{#StartMenuShortcutPrefix}NukeX 中文版{code:ShortcutSuffix}.lnk')
Name: "{#StartMenuShortcutDir}\{#StartMenuShortcutPrefix}Nuke Studio 中文版{code:ShortcutSuffix}"; Filename: "{app}\ChineseLauncher\NukeStudioChineseLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\ChineseLauncher\nuke.ico"; IconIndex: 0; Tasks: startmenuicon; Check: ShortcutSlotAvailable('{#StartMenuShortcutDir}\{#StartMenuShortcutPrefix}Nuke Studio 中文版{code:ShortcutSuffix}.lnk')

[Code]
var
  PayloadNames: TArrayOfString;

function CheckTargetEx(Directory: String; CheckVersion, CheckRunning: Boolean; Message: String; Capacity: Cardinal): Boolean;
external 'CheckTargetEx@files:support.dll stdcall setuponly';
function QueryInstallProcesses(Directory: String): Integer;
external 'QueryInstallProcesses@files:support.dll stdcall setuponly';
function StopInstallProcesses(Directory: String; var Stopped: Cardinal; Message: String; Capacity: Cardinal): Boolean;
external 'StopInstallProcesses@files:support.dll stdcall setuponly';

function CheckTarget(Directory: String; CheckVersion: Boolean; Message: String; Capacity: Cardinal): Boolean;
external 'CheckTarget@files:support.dll stdcall setuponly';
function CheckTargetUninstall(Directory: String; CheckVersion: Boolean; Message: String; Capacity: Cardinal): Boolean;
external 'CheckTarget@{app}\ChineseLauncher\.inno\support.dll stdcall uninstallonly delayload';
procedure InitPayload;
begin
  { Generated from the same explicit payload allowlist as the native packer. }
  #include PayloadCode
end;

function InstallRoot: String;
begin
  Result := AddBackslash(ExpandConstant('{app}')) + 'ChineseLauncher';
end;

function StateFile: String;
begin
  Result := InstallRoot + '\.inno\install-state.ini';
end;

function ShortcutSlotAvailable(Path: String): Boolean;
begin
  { The path may be a user-created shortcut, including one with the same
    display name. Do not overwrite it or claim it for uninstall. }
  Path := ExpandConstant(Path);
  Result := not FileExists(Path) and not DirExists(Path);
end;



function BufferText(Buffer: String): String;
var
  Terminator: Integer;
begin
  Terminator := Pos(#0, Buffer);
  if Terminator > 0 then Result := Copy(Buffer, 1, Terminator - 1)
  else Result := Buffer;
end;

#include "install_instance.iss"
#define ManagedPathLibrary "support.dll"
#include "install_paths.iss"
#include "install_policy.iss"

function ValidateDirectory(Directory: String): String;
var
  Message: String;
begin
  SetLength(Message, 1024);
  if CheckTargetEx(Directory, True, False, Message, 1024) then Result := ''
  else Result := BufferText(Message);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Error: String;
begin
  Result := True;
  if CurPageID <> wpSelectDir then Exit;
  Error := ValidateDirectory(WizardDirValue);
  Result := Error = '';
  if not Result then SuppressibleMsgBox(Error, mbError, MB_OK, IDOK);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ExistingOwner: String;
  RegistryRoot, I: Integer;
begin
  InstallWarnings := '';
  AssociationReady := True;
  LegacyReady := True;
  Result := ValidateDirectory(ExpandConstant('{app}'));
  if Result <> '' then Exit;
  ExistingOwner := GetIniString('Install', 'Owner', '', StateFile);
  if (ExistingOwner <> '') and (ExistingOwner <> '{#ProductId}') then begin
    Result := 'ChineseLauncher 的安装记录属于另一安装器，已停止覆盖。';
    Exit;
  end;
  if ExistingOwner = '' then begin
    { A fresh install may share this directory with user dictionaries, but it
      must never replace an existing file it cannot prove it owns. }
    if FileExists(StateFile) or
       FileExists(InstallRoot + '\.inno\support.dll') then begin
      Result := 'ChineseLauncher 已有未归属的安装文件，请先备份或移开后重试。';
      Exit;
    end;
    for I := 0 to GetArrayLength(PayloadNames) - 1 do
      if FileExists(InstallRoot + '\' + PayloadNames[I]) then begin
        Result := 'ChineseLauncher 已有未归属的汉化文件，请先备份或移开后重试：' + PayloadNames[I];
        Exit;
      end;
  end;
  SelectInstallInstance;

  Result := EnsureInstallReady(ExpandConstant('{app}'));
end;

procedure BackupExistingPayload;
var
  I, Suffix: Integer;
  Source, Target, Base, Backup: String;
begin
  Backup := '';
  for I := 0 to GetArrayLength(PayloadNames) - 1 do begin
    Source := InstallRoot + '\' + PayloadNames[I];
    if FileExists(Source) then begin
      if Backup = '' then begin
        Base := InstallRoot + '\.inno\backups\' + GetDateTimeString('yyyymmdd-hhnnss', '-', ':');
        Backup := Base;
        Suffix := 0;
        while DirExists(Backup) do begin
          Suffix := Suffix + 1;
          Backup := Base + '-' + IntToStr(Suffix);
        end;
      end;
      RequireInstallDirectory(Backup);
      Target := Backup + '\' + PayloadNames[I];
      if not ForceDirectories(ExtractFileDir(Target)) or not CopyFile(Source, Target, True) or
        (GetSHA256OfFile(Source) <> GetSHA256OfFile(Target)) then
        RaiseException('无法完成升级前备份，未开始替换汉化文件：' + Source);
    end;
  end;
  if (Backup <> '') and FileExists(StateFile) then
    if not CopyFile(StateFile, Backup + '\install-state.ini', True) then
      RaiseException('无法备份旧安装记录，未开始替换汉化文件。');
  if Backup <> '' then Log('Pre-install recovery snapshot: ' + Backup);
end;

#include "cleanup.iss"
#include "association.iss"

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then begin
    RequireInstallReady(ExpandConstant('{app}'));
    BackupExistingPayload;
  end;
  if CurStep = ssPostInstall then begin
    DeleteIniSection('Hashes', StateFile);
    if not SetIniString('Install', 'Owner', '{#ProductId}', StateFile) then
      RaiseException('文件已安装，但安装记录无法保存；请保留日志并重新运行安装器。');
    try
      if SharedAssociationAvailable then InstallFileAssociation;
    except
      AddInstallWarning(GetExceptionMessage);
    end;
    try
      if BackupCleanupAllowed(InstallRoot) then CleanupInstallerBackups
      else AddInstallWarning('旧备份目录结构异常，已保留备份。');
    except
      AddInstallWarning(GetExceptionMessage);
    end;
    if not SharedAssociationAvailable and WizardIsTaskSelected('fileassoc') then
      AddInstallWarning('已保留其他安装目录的工程关联，可用此目录的中文快捷方式启动。');
    FinishInstallPolicy;
  end;
end;

procedure InitializeWizard;
begin
  WizardForm.WelcomeLabel1.Alignment := taLeftJustify;
  WizardForm.WelcomeLabel2.Alignment := taLeftJustify;
  WizardForm.FinishedHeadingLabel.Alignment := taLeftJustify;
  WizardForm.FinishedLabel.Alignment := taLeftJustify;
  WizardForm.WelcomeLabel1.Left := ScaleX(24);
  WizardForm.WelcomeLabel1.Width := WizardForm.WelcomePage.ClientWidth - ScaleX(48);
  WizardForm.WelcomeLabel2.Left := ScaleX(24);
  WizardForm.WelcomeLabel2.Width := WizardForm.WelcomePage.ClientWidth - ScaleX(48);
  WizardForm.FinishedHeadingLabel.Left := ScaleX(24);
  WizardForm.FinishedHeadingLabel.Width := WizardForm.FinishedPage.ClientWidth - ScaleX(48);
  WizardForm.FinishedLabel.Left := ScaleX(24);
  WizardForm.FinishedLabel.Width := WizardForm.FinishedPage.ClientWidth - ScaleX(48);
  InitPayload;
end;

function CheckUninstallTarget: Boolean;
var
  Message: String;
begin
  SetLength(Message, 1024);
  Result := CheckTargetUninstall(ExpandConstant('{app}'), False, Message, 1024);
  if not Result then SuppressibleMsgBox(BufferText(Message), mbError, MB_OK, IDOK);
end;

function InitializeUninstall: Boolean;
begin
  InitPayload;
  try
    Result := CheckUninstallTarget;
  finally
    UnloadDLL(InstallRoot + '\.inno\support.dll');
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then begin
    try
      if not CheckUninstallTarget then RaiseException('请先正常关闭 Nuke 后重试。');
    finally
      UnloadDLL(InstallRoot + '\.inno\support.dll');
    end;

    RestoreFileAssociation;
    CleanupInstallerBackups;
    DeleteOwnedFile(StateFile);
  end;
  if CurUninstallStep = usPostUninstall then begin
    { Inno removes the declared payload and its own uninstaller files.
      Remove only empty directories so user-added dictionaries survive. }
    RemoveDir(InstallRoot + '\translations');
    RemoveDir(InstallRoot + '\qt5\translations');
    RemoveDir(InstallRoot + '\qt5');
    RemoveDir(InstallRoot + '\.inno');
    RemoveDir(InstallRoot);
  end;
end;
