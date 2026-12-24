; Per-user setup. Build with build-installer.ps1, which passes the defines.
#define AppName "{cm:ProductName}"

[Setup]
AppId={{6E0B8E0B-1B0C-4C57-9A53-6F0C2C8B7D41}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Fevzierenn
DefaultDirName={localappdata}\Programs\OyunCeviri
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.19041
AppMutex=Local\CompanionHomeSingle
OutputDir={#OutputDir}
OutputBaseFilename=OyunCeviri-Kurulum
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
WizardStyle=modern
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\build\release\oyun_ceviri.exe

[Languages]
Name: "turkish"; MessagesFile: "compiler:Languages\Turkish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
turkish.ProductName=Oyun Çeviri Yardımcısı
english.ProductName=Game Translation Companion
turkish.InterfaceLanguage=tr
english.InterfaceLanguage=en
turkish.SourceFolder=Bu klasör programın kaynak kodunu içeriyor. Lütfen başka bir klasör seçin.
english.SourceFolder=This folder contains the source code of the program. Please choose another folder.
turkish.PythonFailed=Python ayarı yazılamadı.
english.PythonFailed=The Python setting could not be written.
turkish.DeleteData=Kayıtlı DeepL anahtarın, ayarların ve replik geçmişin de silinsin mi?%n%nProgramı yeniden kurmayı düşünüyorsan Hayır seç.
english.DeleteData=Also delete your saved DeepL key, settings and line history?%n%nChoose No if you plan to install the program again.

[Dirs]
Name: "{app}\config\local"

[INI]
; The app starts in the language of the wizard. A choice made in the app wins.
Filename: "{app}\config\local\app.ini"; Section: "app"; Key: "language"; String: "{cm:InterfaceLanguage}"; Flags: createkeyifdoesntexist

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[InstallDelete]
; Files dropped by a newer version must not linger. Only an existing install of
; this app is cleaned; user data lives in other folders.
Type: filesandordirs; Name: "{app}\python"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\tools"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\licenses"; Check: IsUpgrade
Type: filesandordirs; Name: "{app}\build\ocr-candidates"; Check: IsUpgrade

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\build\release\oyun_ceviri.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\build\release\oyun_ceviri.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\build\release\oyun_ceviri.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: files; Name: "{app}\build\ocr-candidates\ppocrv5\venv\pyvenv.cfg"
Type: filesandordirs; Name: "{app}\tools\__pycache__"

[Code]
function IsUpgrade: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\unins000.exe'));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if DirExists(ExpandConstant('{app}\.git')) or FileExists(ExpandConstant('{app}\CMakeLists.txt')) then
    Result := CustomMessage('SourceFolder');
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Lines: TArrayOfString;
begin
  if CurStep <> ssPostInstall then exit;
  // The app finds the bundled Python through this absolute path.
  SetArrayLength(Lines, 1);
  Lines[0] := 'home = ' + ExpandConstant('{app}\python');
  if not SaveStringsToUTF8FileWithoutBOM(
    ExpandConstant('{app}\build\ocr-candidates\ppocrv5\venv\pyvenv.cfg'), Lines, False) then
    RaiseException(CustomMessage('PythonFailed'));
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if (CurUninstallStep <> usPostUninstall) or UninstallSilent then exit;
  if not (DirExists(ExpandConstant('{app}\config\local')) or
    DirExists(ExpandConstant('{app}\build\translation-context'))) then exit;
  if SuppressibleMsgBox(CustomMessage('DeleteData'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) <> IDYES then exit;
  DelTree(ExpandConstant('{app}\config\local'), True, True, True);
  DelTree(ExpandConstant('{app}\build\translation-context'), True, True, True);
  DelTree(ExpandConstant('{app}\logs'), True, True, True);
  RemoveDir(ExpandConstant('{app}\config'));
  RemoveDir(ExpandConstant('{app}\build'));
  RemoveDir(ExpandConstant('{app}'));
end;
