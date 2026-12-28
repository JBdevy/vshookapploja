; Instalador Windows x64 do Bronze Keys nativo (Inno Setup 6).
; A versão vem de BRONZE_VERSION e a pasta do app pronto (exe, resources e DLLs do C++) de BRONZE_STAGE.
; Instala só para o usuário, como a versão antiga (Tauri/WebView), que sai no lugar desta.
#define AppName "Bronze Keys"
#define AppVersion GetEnv("BRONZE_VERSION")
#define Stage GetEnv("BRONZE_STAGE")
#if AppVersion == ""
  #define AppVersion "0.0.0"
#endif

[Setup]
AppId={{6B0B1B0E-7C1D-4E57-9A53-5B2E0C7D2A41}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Hook Developer
DefaultDirName={localappdata}\Programs\{#AppName}
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
MinVersion=10.0
OutputDir=..\..\build\release
OutputBaseFilename={#AppName} Windows
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\..\src-tauri\icons\icon.ico
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\{#AppName}.exe
CloseApplications=yes

[Languages]
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[InstallDelete]
; Atualização: os recursos da versão anterior saem inteiros antes dos novos.
Type: filesandordirs; Name: "{app}\resources"

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppName}.exe"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppName}.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppName}.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
const
  OldKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\Bronze Keys';

{ Pasta da versão 1.x (WebView). Vazio quando ela não está instalada. }
function OldDirectory(): String;
var
  Command: String;
begin
  Result := '';
  if RegQueryStringValue(HKCU, OldKey, 'UninstallString', Command) then
  begin
    Command := RemoveQuotes(Command);
    if FileExists(Command) and FileExists(ExtractFilePath(Command) + 'hook-keys-desktop.exe') then
      Result := RemoveBackslash(ExtractFilePath(Command));
  end;
end;

function InitializeSetup(): Boolean;
begin
  Result := True;
  if OldDirectory() <> '' then
    Result := SuppressibleMsgBox(
      'O Bronze Keys {#AppVersion} é um aplicativo novo e entra no lugar da versão que está neste computador.' + #13#10#13#10 +
      'Os seus presets não passam sozinhos. Para levar tudo: abra a versão atual, vá em Settings, faça o backup e, ' +
      'depois de instalar, importe esse arquivo no Settings do novo Bronze Keys.' + #13#10#13#10 +
      'Já fez o backup e quer continuar?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDYES) = IDYES;
end;

{ A versão 1.x sai depois que a nova está copiada. Os dados dela ficam no computador. }
procedure CurStepChanged(CurStep: TSetupStep);
var
  Directory: String;
  Code: Integer;
begin
  if CurStep <> ssPostInstall then Exit;
  Directory := OldDirectory();
  if Directory = '' then Exit;
  { _?= faz o desinstalador esperar terminar em vez de continuar em segundo plano. }
  Exec(Directory + '\uninstall.exe', '/S _?=' + Directory, '', SW_HIDE, ewWaitUntilTerminated, Code);
  DeleteFile(Directory + '\uninstall.exe');
  RemoveDir(Directory);
end;
