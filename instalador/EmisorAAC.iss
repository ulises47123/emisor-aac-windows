; Instalador de Emisor AAC (Inno Setup 6/7).
; Se compila con:  ISCC.exe instalador\EmisorAAC.iss   (después de herramientas\compilar.ps1, que arma la carpeta dist\)
#define Version "1.0.0"

[Setup]
AppId={{B6F1A3C2-6D7E-4C55-9E1A-EA1C0A2C8E11}
AppName=Emisor AAC
AppVersion={#Version}
AppVerName=Emisor AAC {#Version}
AppPublisher=ulises47123
AppPublisherURL=https://github.com/ulises47123/emisor-aac-windows
AppSupportURL=https://github.com/ulises47123/emisor-aac-windows/issues
DefaultDirName={autopf}\Emisor AAC
DefaultGroupName=Emisor AAC
DisableProgramGroupPage=yes
OutputDir=..\salida
OutputBaseFilename=EmisorAAC-Instalador-{#Version}
SetupIconFile=..\interfaz\icono.ico
UninstallDisplayIcon={app}\EmisorAAC.exe
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
CloseApplications=yes
InfoBeforeFile=..\docs\ANTES_DE_INSTALAR.txt

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "escritorio"; Description: "Crear un acceso directo en el escritorio"
Name: "inicio"; Description: "Abrir Emisor AAC al prender la PC (queda junto al reloj)"

[Files]
Source: "..\dist\EmisorAAC.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\emisor.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\herramientas\*"; DestDir: "{app}\herramientas"; Flags: ignoreversion
Source: "..\dist\docs\*"; DestDir: "{app}\docs"; Flags: ignoreversion recursesubdirs
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENCIA.txt"
Source: "..\TERCEROS.md"; DestDir: "{app}"; DestName: "TERCEROS.txt"

[Icons]
Name: "{group}\Emisor AAC"; Filename: "{app}\EmisorAAC.exe"
Name: "{group}\Guía de uso"; Filename: "{app}\docs\GUIA_DE_USO.html"
Name: "{group}\Emergencia - volver al Bluetooth de Windows"; Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\herramientas\emergencia_bluetooth_windows.ps1"""
Name: "{group}\Desinstalar Emisor AAC"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Emisor AAC"; Filename: "{app}\EmisorAAC.exe"; Tasks: escritorio

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "EmisorAAC"; ValueData: """{app}\EmisorAAC.exe"" --minimizado"; Tasks: inicio; Flags: uninsdeletevalue

[Run]
Filename: "{app}\EmisorAAC.exe"; Description: "Abrir Emisor AAC ahora"; Flags: postinstall nowait skipifsilent runasoriginaluser

[UninstallRun]
; antes de borrar: cerrar el programa, devolver el sonido a la notebook y el Bluetooth a Windows
Filename: "{sys}\taskkill.exe"; Parameters: "/f /im EmisorAAC.exe"; Flags: runhidden; RunOnceId: "cerrar_ventana"
Filename: "{sys}\taskkill.exe"; Parameters: "/f /im emisor.exe"; Flags: runhidden; RunOnceId: "cerrar_emisor"
Filename: "{app}\emisor.exe"; Parameters: "--restaurar-salida"; Flags: runhidden; RunOnceId: "restaurar_sonido"
Filename: "{app}\EmisorAAC.exe"; Parameters: "--cambiar-modo windows"; Flags: runhidden; RunOnceId: "bluetooth_windows"

[Code]
// Si hay una versión abierta, cerrarla antes de copiar los archivos.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  R: Integer;
begin
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/f /im EmisorAAC.exe', '', SW_HIDE, ewWaitUntilTerminated, R);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/f /im emisor.exe', '', SW_HIDE, ewWaitUntilTerminated, R);
  Result := '';
end;
