; Inno Setup script for EterProto ReMIX. Built by make_installer.py, which passes
; AppVersion, Arch (x64 or x86), StageDir (the package\package.py stage) and OutputDir via /D.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef Arch
  #define Arch "x64"
#endif
#ifndef StageDir
  #define StageDir SourcePath + "..\dist\stage-" + Arch
#endif
#ifndef OutputDir
  #define OutputDir SourcePath + "..\dist"
#endif

#define AppGuid "F6C2DC4E-2A20-4C06-B097-28503D966F01"

[Setup]
AppId={{{#AppGuid}}
AppName=EterProto ReMIX
AppVersion={#AppVersion}
AppVerName=EterProto ReMIX {#AppVersion}
AppPublisher=martysama0134
DefaultDirName={autopf}\EterProto ReMIX
DefaultGroupName=EterProto ReMIX
DisableProgramGroupPage=yes
; Per-user install by default (no UAC, the .bat helpers can write next to the exe);
; the dialog offers an all-users install instead.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
; The x86 setup runs anywhere and installs as a 32-bit program; both share the AppId, so either one upgrades the other.
#if Arch == "x64"
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
#endif
OutputDir={#OutputDir}
OutputBaseFilename=eterproto-remix-{#AppVersion}-{#Arch}-setup
SetupIconFile={#SourcePath}..\resources\eterproto.ico
UninstallDisplayIcon={app}\eterproto-gui.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ChangesEnvironment=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "addtopath"; Description: "Add eterproto-cli.exe to PATH"; GroupDescription: "Command line:"; Flags: unchecked
; Ticked on the tasks page when an AI agent folder exists and no earlier install recorded a choice (see
; CurPageChanged); a silent install never sees that page, so it needs /TASKS=agentskill. Upgrades keep the
; recorded choice, so a silent upgrade after an install with the skill refreshes it.
Name: "agentskill"; Description: "Install the EterProto ReMIX skill for AI coding agents (Claude Code, Codex, Cursor, Gemini CLI, Copilot...)"; GroupDescription: "AI agents:"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\EterProto ReMIX"; Filename: "{app}\eterproto-gui.exe"
Name: "{autodesktop}\EterProto ReMIX"; Filename: "{app}\eterproto-gui.exe"; Tasks: desktopicon

[Run]
; runasoriginaluser: the skill goes to the profile of the user who started setup, also when an all-users
; install elevated with another account. [UninstallRun] has no such flag.
Filename: "{app}\eterproto-cli.exe"; Parameters: "install-skill"; StatusMsg: "Installing the AI agent skill..."; Tasks: agentskill; Flags: runhidden runasoriginaluser
Filename: "{app}\eterproto-gui.exe"; Description: "{cm:LaunchProgram,EterProto ReMIX}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\eterproto-cli.exe"; Parameters: "uninstall-skill"; Tasks: agentskill; Flags: runhidden; RunOnceId: "UninstallSkill"

[Code]
// PATH lives in HKCU for a per-user install and in HKLM for an all-users one.
function EnvRoot: Integer;
begin
  if IsAdminInstallMode then
    Result := HKEY_LOCAL_MACHINE
  else
    Result := HKEY_CURRENT_USER;
end;

function EnvKey: String;
begin
  if IsAdminInstallMode then
    Result := 'SYSTEM\CurrentControlSet\Control\Session Manager\Environment'
  else
    Result := 'Environment';
end;

procedure AddToPath(Dir: String);
var
  Paths: String;
begin
  if not RegQueryStringValue(EnvRoot, EnvKey, 'Path', Paths) then
    Paths := '';
  if Pos(';' + Uppercase(Dir) + ';', ';' + Uppercase(Paths) + ';') > 0 then
    exit;
  if (Paths <> '') and (Paths[Length(Paths)] <> ';') then
    Paths := Paths + ';';
  RegWriteExpandStringValue(EnvRoot, EnvKey, 'Path', Paths + Dir);
end;

procedure RemoveFromPath(Dir: String);
var
  Paths: String;
  P: Integer;
begin
  if not RegQueryStringValue(EnvRoot, EnvKey, 'Path', Paths) then
    exit;
  Paths := ';' + Paths + ';';
  P := Pos(';' + Uppercase(Dir) + ';', Uppercase(Paths));
  if P = 0 then
    exit;
  Delete(Paths, P, Length(Dir) + 1);
  RegWriteExpandStringValue(EnvRoot, EnvKey, 'Path', Copy(Paths, 2, Length(Paths) - 2));
end;

var
  SkillDefaultDone: Boolean;

function ListHasSkill(Root: Integer; Value: String): Boolean;
var
  Tasks: String;
begin
  Result := RegQueryStringValue(Root, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#AppGuid}}_is1', Value, Tasks)
    and (Pos(',agentskill,', ',' + Lowercase(Tasks) + ',') > 0);
end;

// True once an install has recorded a yes or no for the skill (1.0.0 had no such task).
function SkillChoiceRecorded: Boolean;
begin
  Result := ListHasSkill(HKEY_CURRENT_USER, 'Inno Setup: Selected Tasks') or ListHasSkill(HKEY_CURRENT_USER, 'Inno Setup: Deselected Tasks')
    or ListHasSkill(HKEY_LOCAL_MACHINE, 'Inno Setup: Selected Tasks') or ListHasSkill(HKEY_LOCAL_MACHINE, 'Inno Setup: Deselected Tasks');
end;

function AgentFolderFound: Boolean;
var
  Home: String;
begin
  Home := GetEnv('USERPROFILE');
  Result := DirExists(Home + '\.claude') or DirExists(Home + '\.codex') or DirExists(Home + '\.agents')
    or DirExists(Home + '\.gemini') or DirExists(Home + '\.cursor') or DirExists(Home + '\.copilot')
    or DirExists(Home + '\.cline') or DirExists(Home + '\.kiro') or DirExists(Home + '\.junie')
    or DirExists(Home + '\.augment') or DirExists(Home + '\.codeium\windsurf') or DirExists(Home + '\.config\opencode');
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpSelectTasks) and not SkillDefaultDone then
  begin
    SkillDefaultDone := True;
    if not SkillChoiceRecorded and AgentFolderFound then
      WizardSelectTasks('agentskill');
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and WizardIsTaskSelected('addtopath') then
    AddToPath(ExpandConstant('{app}'));
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    RemoveFromPath(ExpandConstant('{app}'));
end;
