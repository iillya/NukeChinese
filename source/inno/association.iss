{ A private per-user project ProgID. Never rewrite Foundry's ProgID or
  Windows UserChoice. Isolated test builds use a private HKCU subtree. }
function AssociationBase: String;
begin
  #ifdef TestMode
  Result := 'Software\NukeChinese\InstallerTests\Classes\';
  #else
  Result := 'Software\Classes\';
  #endif
end;

function AssociationId: String;
begin
  Result := 'NukeChinese.Project';
end;

function AssociationCommand: String;
begin
  Result := '"' + InstallRoot + '\NukeChineseLauncher.exe" "%1"';
end;

function AssociationIcon: String;
begin
  Result := '"' + InstallRoot + '\nuke.ico",0';
end;

procedure RestoreFileAssociation;
var
  Base, Current, Previous, Command, Icon: String;
begin
  if GetIniString('FileAssociation', 'Managed', '', StateFile) <> '1' then Exit;
  Base := AssociationBase;
  if RegQueryStringValue(HKCU, Base + '.nk', '', Current) and
     (Current = AssociationId) then begin
    Previous := GetIniString('FileAssociation', 'Previous', '', StateFile);
    if GetIniString('FileAssociation', 'HadDefault', '0', StateFile) = '1' then begin
      if not RegWriteStringValue(HKCU, Base + '.nk', '', Previous) then
        RaiseException('无法恢复 .nk 原有文件关联。');
    end else begin
      if not RegDeleteValue(HKCU, Base + '.nk', '') then
        RaiseException('无法移除 .nk 中文启动关联。');
      RegDeleteKeyIfEmpty(HKCU, Base + '.nk');
    end;
  end;
  { Remove only values written by this installer. Users may add a custom verb
    or other value below our ProgID after installation. }
  if RegQueryStringValue(HKCU, Base + AssociationId + '\shell\open\command', '', Command) and
     (Command = AssociationCommand) then begin
    if not RegDeleteValue(HKCU, Base + AssociationId + '\shell\open\command', '') then
      RaiseException('无法清理中文启动器的打开命令。');
    RegDeleteKeyIfEmpty(HKCU, Base + AssociationId + '\shell\open\command');
    RegDeleteKeyIfEmpty(HKCU, Base + AssociationId + '\shell\open');
    RegDeleteKeyIfEmpty(HKCU, Base + AssociationId + '\shell');
  end;
  { These writes precede the open command during installation. A failed later
    write must still clean each matching value, while preserving user values. }
  if RegQueryStringValue(HKCU, Base + AssociationId + '\DefaultIcon', '', Icon) and
     (Icon = AssociationIcon) then begin
    if not RegDeleteValue(HKCU, Base + AssociationId + '\DefaultIcon', '') then
      RaiseException('无法清理中文启动器的文件图标。');
    RegDeleteKeyIfEmpty(HKCU, Base + AssociationId + '\DefaultIcon');
  end;
  if RegQueryStringValue(HKCU, Base + AssociationId, '', Current) and
     (Current = 'Nuke 工程') then
    if not RegDeleteValue(HKCU, Base + AssociationId, '') then
      RaiseException('无法清理中文启动器的文件类型名称。');
  RegDeleteKeyIfEmpty(HKCU, Base + AssociationId);
  DeleteIniSection('FileAssociation', StateFile);
end;

procedure InstallFileAssociation;
var
  Base, Current, HadDefault: String;
begin
  if not WizardIsTaskSelected('fileassoc') then begin
    RestoreFileAssociation;
    Exit;
  end;
  Base := AssociationBase;
  Current := '';
  HadDefault := '0';
  if RegValueExists(HKCU, Base + '.nk', '') then begin
    if not RegQueryStringValue(HKCU, Base + '.nk', '', Current) then
      RaiseException('.nk 关联格式异常，未修改原设置。');
    HadDefault := '1';
  end;
  { Keep the original backup across upgrades. }
  if (GetIniString('FileAssociation', 'Managed', '', StateFile) <> '1') or
     (Current <> AssociationId) then begin
    if not SetIniString('FileAssociation', 'Previous', Current, StateFile) or
       not SetIniString('FileAssociation', 'HadDefault', HadDefault, StateFile) or
       not SetIniString('FileAssociation', 'Managed', '1', StateFile) then
      RaiseException('无法备份原文件关联，未修改原设置。');
  end;
  try
    if not RegWriteStringValue(HKCU, Base + AssociationId, '', 'Nuke 工程') or
       not RegWriteStringValue(HKCU, Base + AssociationId + '\DefaultIcon', '', AssociationIcon) or
       not RegWriteStringValue(HKCU, Base + AssociationId + '\shell\open\command', '', AssociationCommand) or
       not RegWriteStringValue(HKCU, Base + '.nk', '', AssociationId) then
      RaiseException('无法注册 .nk 中文启动关联。');
  except
    RestoreFileAssociation;
    RaiseException('文件关联设置失败，已尝试恢复原设置；请查看安装日志。');
  end;
end;
