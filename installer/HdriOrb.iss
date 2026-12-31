; HDRI Orb installer (Inno Setup 6). Per-user: no administrator rights required.
#ifndef AppVersion
  #error Build through build.ps1, which passes AppVersion
#endif
#define AppName "HDRI Orb"
#define ProgId "HDRIOrb.Image"
#define Clsid "{B7D1C0A4-5E2F-4C39-8A6D-21F3E94C7B58}"
#define ThumbIID "{e357fccd-a995-4576-b01f-234630154e96}"

[Setup]
AppId={{4F0C2A6B-93E1-4D57-B0C8-6E1A7D25F9C3}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Adriano Cori
AppCopyright=Copyright (c) 2026 Adriano Cori
VersionInfoVersion={#AppVersion}
DefaultDirName={localappdata}\Programs\{#AppName}
DisableDirPage=auto
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.17763
AppMutex=HDRIOrbViewer
CloseApplications=no
ChangesAssociations=yes
OutputDir=..\dist
OutputBaseFilename=HDRI-Orb-{#AppVersion}-setup
SetupIconFile=..\src\HdriOrb.ico
UninstallDisplayIcon={app}\HdriOrb.exe
UninstallDisplayName={#AppName}
WizardStyle=modern
WizardSmallImageFile=wizard-small.bmp
Compression=lzma2/max
SolidCompression=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[CustomMessages]
en.TaskDefault=Open .hdr and .exr files with HDRI Orb by default (Windows may ask you to confirm once)
it.TaskDefault=Apri i file .hdr e .exr con HDRI Orb (Windows potrebbe chiedere conferma una volta)
en.TypeName=HDR image
it.TypeName=Immagine HDR
en.AppDesc=Sphere thumbnails and viewer for HDRI panoramas (.hdr, .exr)
it.AppDesc=Anteprime a sfera e visualizzatore per panorami HDRI (.hdr, .exr)

[Tasks]
Name: "makedefault"; Description: "{cm:TaskDefault}"

[Files]
Source: "..\build\bin\HdriOrb.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\bin\HdriOrbShell.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\build\THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\HdriOrb.exe"; Comment: "{cm:AppDesc}"

[Registry]
; Thumbnail provider
Root: HKCU; Subkey: "Software\Classes\CLSID\{{#Clsid}"; ValueType: string; ValueData: "HDRI Orb thumbnail provider"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\CLSID\{{#Clsid}\InprocServer32"; ValueType: string; ValueData: "{app}\HdriOrbShell.dll"
Root: HKCU; Subkey: "Software\Classes\CLSID\{{#Clsid}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"
; File type
Root: HKCU; Subkey: "Software\Classes\{#ProgId}"; ValueType: string; ValueData: "{cm:TypeName}"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\{#ProgId}\DefaultIcon"; ValueType: string; ValueData: "{app}\HdriOrb.exe,0"
Root: HKCU; Subkey: "Software\Classes\{#ProgId}\shell\open\command"; ValueType: string; ValueData: """{app}\HdriOrb.exe"" ""%1"""
Root: HKCU; Subkey: "Software\Classes\.hdr\OpenWithProgids"; ValueType: string; ValueName: "{#ProgId}"; ValueData: ""; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKCU; Subkey: "Software\Classes\.exr\OpenWithProgids"; ValueType: string; ValueName: "{#ProgId}"; ValueData: ""; Flags: uninsdeletevalue uninsdeletekeyifempty
; Treatment 0: no square drop shadow behind the round thumbnails, whichever app opens the files
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.hdr"; ValueType: dword; ValueName: "Treatment"; ValueData: "0"; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKCU; Subkey: "Software\Classes\SystemFileAssociations\.exr"; ValueType: dword; ValueName: "Treatment"; ValueData: "0"; Flags: uninsdeletevalue uninsdeletekeyifempty
; Settings > Apps > Default apps
Root: HKCU; Subkey: "Software\{#AppName}"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\{#AppName}\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#AppName}"
Root: HKCU; Subkey: "Software\{#AppName}\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "{cm:AppDesc}"
Root: HKCU; Subkey: "Software\{#AppName}\Capabilities"; ValueType: string; ValueName: "ApplicationIcon"; ValueData: "{app}\HdriOrb.exe,0"
Root: HKCU; Subkey: "Software\{#AppName}\Capabilities\FileAssociations"; ValueType: string; ValueName: ".hdr"; ValueData: "{#ProgId}"
Root: HKCU; Subkey: "Software\{#AppName}\Capabilities\FileAssociations"; ValueType: string; ValueName: ".exr"; ValueData: "{#ProgId}"
Root: HKCU; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "{#AppName}"; ValueData: "Software\{#AppName}\Capabilities"; Flags: uninsdeletevalue

[Code]
// The per-extension settings may already belong to another program, so they are not plain
// [Registry] entries: the previous value is saved on install and put back on uninstall.
const
  BackupKey = 'Software\{#AppName}\Backup';

function ExtKey(Ext: String): String;
begin
  Result := 'Software\Classes\' + Ext;
end;

function ThumbKey(Ext: String): String;
begin
  Result := ExtKey(Ext) + '\ShellEx\{#ThumbIID}';
end;

procedure TakeOver(Key, Name, Ours: String);
var
  Cur: String;
begin
  if RegQueryStringValue(HKCU, Key, '', Cur) and (Cur <> '') and (CompareText(Cur, Ours) <> 0) then
    RegWriteStringValue(HKCU, BackupKey, Name, Cur);
  RegWriteStringValue(HKCU, Key, '', Ours);
end;

procedure GiveBack(Key, Name, Ours: String);
var
  Cur, Old: String;
begin
  if not RegQueryStringValue(HKCU, Key, '', Cur) or (CompareText(Cur, Ours) <> 0) then
    exit;  // someone else has changed it since: not ours to touch
  if RegQueryStringValue(HKCU, BackupKey, Name, Old) and (Old <> '') then
    RegWriteStringValue(HKCU, Key, '', Old)
  else
    RegDeleteValue(HKCU, Key, '');
  RegDeleteValue(HKCU, BackupKey, Name);
end;

procedure Apply(Ext: String);
begin
  TakeOver(ThumbKey(Ext), 'Thumb' + Ext, '{#Clsid}');
  if WizardIsTaskSelected('makedefault') then
    TakeOver(ExtKey(Ext), 'Default' + Ext, '{#ProgId}')
  else
    GiveBack(ExtKey(Ext), 'Default' + Ext, '{#ProgId}');
end;

procedure Restore(Ext: String);
begin
  GiveBack(ThumbKey(Ext), 'Thumb' + Ext, '{#Clsid}');
  GiveBack(ExtKey(Ext), 'Default' + Ext, '{#ProgId}');
  RegDeleteKeyIfEmpty(HKCU, ThumbKey(Ext));
  RegDeleteKeyIfEmpty(HKCU, ExtKey(Ext) + '\ShellEx');
end;

// Windows keeps a thumbnail DLL loaded for a while. A loaded file cannot be overwritten or
// deleted, but it can be renamed, so an update never needs a restart.
procedure ReleaseDll(Wait: Integer; MoveTo: String);
var
  Dll: String;
  I: Integer;
begin
  Dll := ExpandConstant('{app}\HdriOrbShell.dll');
  for I := 0 to Wait do begin
    if not FileExists(Dll) or DeleteFile(Dll) then exit;
    Sleep(500);
  end;
  RenameFile(Dll, MoveTo + '\HdriOrbShell-' + GetDateTimeString('yyyymmddhhnnss', #0, #0) + '.old');
end;

procedure DeleteOld;
var
  F: TFindRec;
begin
  if FindFirst(ExpandConstant('{app}\HdriOrbShell-*.old'), F) then
  try
    repeat
      DeleteFile(ExpandConstant('{app}\') + F.Name);
    until not FindNext(F);
  finally
    FindClose(F);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then begin
    DeleteOld;
    ReleaseDll(0, ExpandConstant('{app}'));
  end;
  if CurStep = ssPostInstall then begin
    Apply('.hdr');
    Apply('.exr');
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then begin
    Restore('.hdr');
    Restore('.exr');
    DeleteOld;
    ReleaseDll(10, ExpandConstant('{%TEMP}'));
  end;
  if CurUninstallStep = usPostUninstall then begin
    RegDeleteKeyIfEmpty(HKCU, ExtKey('.hdr'));
    RegDeleteKeyIfEmpty(HKCU, ExtKey('.exr'));
  end;
end;
