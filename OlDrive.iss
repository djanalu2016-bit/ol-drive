; Ol Producciones Drive - instalador de Windows (Inno Setup 6).
; Con pagina de licencia. Sin voz propia. Accesible con lector de pantalla.

#define AppName "Ol Producciones Drive"
#define AppVersion "0.4.3"
#define AppPublisher "Ol Producciones"

[Setup]
; Página de licencia de OL Producciones: se muestra y hay que aceptarla para instalar.
LicenseFile=LICENSE
AppId={{5E1B7C24-9A3D-4F6B-8C21-7D0E4B9A6F13}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\Ol Producciones Drive
DefaultGroupName=Ol Producciones Drive
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=Instalar-Ol-Producciones-Drive-{#AppVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\OlDrivePanel.exe
AllowNoIcons=yes
CloseApplications=yes

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "desktopicon"; Description: "Crear un acceso directo en el escritorio"; GroupDescription: "Accesos directos:"; Flags: unchecked

[Files]
Source: "LICENSE"; DestDir: "{app}"; DestName: "licencia.txt"; Flags: ignoreversion
Source: "build\src\win\Release\OlDrivePanel.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\src\win\Release\OlDriveShare.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "cacert.pem"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\Ol Producciones Drive"; Filename: "{app}\OlDrivePanel.exe"
Name: "{group}\Desinstalar Ol Producciones Drive"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Ol Producciones Drive"; Filename: "{app}\OlDrivePanel.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\OlDrivePanel.exe"; Description: "Abrir Ol Producciones Drive ahora"; Flags: nowait postinstall skipifsilent
