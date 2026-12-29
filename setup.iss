#define Runtime GetEnv("USERPROFILE") + "\.nuget\packages\microsoft.windowsappsdk.runtime\1.8.260710003"
[Setup]
AppId=TaskViewX.Preview.01
AppName=TaskViewX
AppVersion=0.12.1
AppVerName=TaskViewX 0.12.1 Preview
DefaultDirName={localappdata}\Programs\TaskViewX
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.22000
DisableProgramGroupPage=yes
DisableDirPage=yes
DisableWelcomePage=yes
OutputDir=dist
OutputBaseFilename=TaskViewX-0.12.1-preview-x64
Compression=lzma2/fast
SolidCompression=no
WizardStyle=modern
SetupIconFile=assets\taskviewx.ico
UninstallDisplayIcon={app}\TaskViewX.exe
CloseApplications=yes
CloseApplicationsFilter=TaskViewX*.exe
RestartApplications=no
[Files]
Source: "build\Release\TaskViewX.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\TaskViewX.Settings.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "assets\taskviewx.ico"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\Microsoft.WindowsAppRuntime.Bootstrap.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\crt\*.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Runtime}\tools\MSIX\win10-x64\Microsoft.WindowsAppRuntime.1.8.msix"; DestDir: "{tmp}"; Flags: deleteafterinstall
Source: "{#Runtime}\tools\MSIX\win10-x64\Microsoft.WindowsAppRuntime.DDLM.1.8.msix"; DestDir: "{tmp}"; Flags: deleteafterinstall
Source: "{#Runtime}\license.txt"; DestDir: "{app}"; DestName: "Runtime-License.txt"
Source: "{#Runtime}\NOTICE.txt"; DestDir: "{app}"
Source: "README.md"; DestDir: "{app}"
[Icons]
Name: "{userprograms}\TaskViewX"; Filename: "{app}\TaskViewX.Settings.exe"
Name: "{userprograms}\TaskViewX - Restore Windows"; Filename: "{app}\TaskViewX.exe"; Parameters: "--restore"
[Run]
Filename: "{app}\TaskViewX.Settings.exe"; Description: "TaskViewX"; Flags: postinstall nowait skipifsilent
[UninstallRun]
Filename: "{app}\TaskViewX.exe"; Parameters: "--restore"; Flags: runhidden waituntilterminated
[Code]
procedure CurStepChanged(CurStep: TSetupStep);
var ResultCode: Integer; Cmd: String;
begin
 if CurStep=ssPostInstall then begin
  Cmd := '-NoProfile -NonInteractive -Command "try { $ErrorActionPreference=''Stop''; if(!(Get-AppxPackage Microsoft.WindowsAppRuntime.1.8 | Where-Object Architecture -eq X64)){Add-AppxPackage -Path .\Microsoft.WindowsAppRuntime.1.8.msix}; if(!(Get-AppxPackage Microsoft.WinAppRuntime.DDLM.8000* | Where-Object Architecture -eq X64)){Add-AppxPackage -Path .\Microsoft.WindowsAppRuntime.DDLM.1.8.msix} }catch{exit 1}"';
  if (not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),Cmd,ExpandConstant('{tmp}'),SW_HIDE,ewWaitUntilTerminated,ResultCode)) or (ResultCode<>0) then
   SuppressibleMsgBox('Windows App Runtime 1.8 x64 is required for Settings.',mbError,MB_OK,IDOK);
 end;
end;
