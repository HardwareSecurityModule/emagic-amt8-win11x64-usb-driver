; SPDX-License-Identifier: Apache-2.0
#define Version "2.0.0"
#define Driver "AMT8Native200.dll"
#ifdef IsolatedTest
  #define Root "HKCU"
  #define Reg64 "Software\AMT8NativeTest200\View64"
  #define Reg32 "Software\AMT8NativeTest200\View32"
  #define Dir64 "{app}\test64"
  #define Dir32 "{app}\test32"
#else
  #define Reg64 "SOFTWARE\Microsoft\Windows NT\CurrentVersion\Drivers32"
  #define Reg32 Reg64
  #define Dir64 "{sys}"
  #define Dir32 "{syswow64}"
#endif

[Setup]
SourceDir=..
#ifdef IsolatedTest
AppId=AMT8NativeIsolatedTest200
AppName=AMT8 Native Isolated Test
DefaultDirName={localappdata}\AMT8NativeIsolatedTest200
PrivilegesRequired=lowest
OutputDir=test-output
OutputBaseFilename=Isolated-Test
CreateUninstallRegKey=no
#else
AppId=HardwareSecurityModule.AMT8Native
AppName=AMT8 Native
DefaultDirName={autopf}\AMT8 Native
PrivilegesRequired=admin
OutputDir=dist
OutputBaseFilename=AMT8-Native-{#Version}-Windows-x64-Setup
#endif
AppVersion={#Version}
AppPublisher=HardwareSecurityModule
AppPublisherURL=https://github.com/HardwareSecurityModule/emagic-amt8-win11x64-usb-driver
AppSupportURL=https://github.com/HardwareSecurityModule/emagic-amt8-win11x64-usb-driver/issues
VersionInfoVersion={#Version}.0
VersionInfoDescription=AMT8 Native MIDI driver setup
SetupArchitecture=x64
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.22000
WizardStyle=modern dynamic
DisableWelcomePage=no
DisableDirPage=yes
UsePreviousAppDir=no
DisableProgramGroupPage=yes
AllowNoIcons=yes
LicenseFile=LICENSE
InfoBeforeFile=docs\USB-RECOVERY.txt
Compression=lzma2
SolidCompression=yes
SetupMutex=AMT8NativeSetup100
CloseApplications=no
RestartApplications=no
UninstallDisplayName=AMT8 Native MIDI Driver {#Version} Experimental
UninstallDisplayIcon={sys}\mmsys.cpl
ChangesAssociations=no

[UninstallDelete]
Type: files; Name: "{app}\previous-02.txt"

[Messages]
WelcomeLabel1=Experimental AMT8 Native {#Version}
WelcomeLabel2=Connect one powered Emagic AMT8 before continuing. Close all MIDI applications.%n%nSetup installs eight MIDI inputs and eight outputs for 32-bit and 64-bit apps. It keeps working WinUSB settings. If missing, Setup offers an optional USB change with temporary local certificate trust. Read the USB guide before continuing.%n%nThis community driver is unsigned. Read the included guide before using it in a live session.
FinishedLabel=Open your MIDI application and choose AMT8-in:1 through AMT8-in:8 and AMT8-out:1 through AMT8-out:8. The numbers match the physical ports.%n%nThe driver loads automatically when you open a MIDI port.

[Files]
#ifndef IsolatedTest
Source: "out\x86_64\amt8-usb.exe"; Flags: dontcopy
Source: "out\usb-source.zip"; DestDir: "{app}"; Flags: ignoreversion
#endif
Source: "docs\USB-RECOVERY.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "installer\usb\COPYING-LGPL"; DestDir: "{app}"; Flags: ignoreversion
Source: "installer\usb\COPYING"; DestDir: "{app}"; Flags: ignoreversion
Source: "out\x86_64\check-usb.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "out\x86_64\winmm-check.exe"; DestDir: "{app}"; DestName: "check-ports64.exe"; Flags: ignoreversion
Source: "out\i686\winmm-check.exe"; DestDir: "{app}"; DestName: "check-ports32.exe"; Flags: ignoreversion
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "docs\Getting started.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "out\x86_64\amt8-native.dll"; DestDir: "{#Dir64}"; DestName: "{#Driver}"; Flags: onlyifdoesntexist uninsrestartdelete
Source: "out\i686\amt8-native.dll"; DestDir: "{#Dir32}"; DestName: "{#Driver}"; Flags: onlyifdoesntexist uninsrestartdelete; AfterInstall: RegisterPorts

#ifndef IsolatedTest
[Icons]
Name: "{commonprograms}\AMT8 Native\Getting started"; Filename: "{app}\Getting started.txt"

[Run]
Filename: "{app}\Getting started.txt"; Description: "Open the setup and troubleshooting guide"; Flags: shellexec postinstall skipifsilent unchecked
#endif

[Code]
const
#ifdef IsolatedTest
  Root64 = HKCU;
  Root32 = HKCU;
#else
  Root64 = HKLM64;
  Root32 = HKLM32;
#endif
  Key64 = '{#Reg64}';
  Key32 = '{#Reg32}';
  Dll = '{#Driver}';
  OldDll = 'AMT8NativeTrial02.dll';
var
  Slot: String;
  Registered, Completed, Extracted, Upgrade, USBExtracted, NeedUSB: Boolean;

function SlotName(N: Integer): String;
begin
  Result := 'midi';
  if N > 0 then Result := Result + IntToStr(N);
end;

function Owned(Root: Integer; Key, Name: String): Boolean;
var V: String;
begin
  Result := RegQueryStringValue(Root, Key, Name, V) and (CompareText(V, Dll) = 0);
end;

function NativeExists(Root: Integer; Key, Name: String): Boolean;
var V: String;
begin
  Result := RegQueryStringValue(Root, Key, Name, V) and
            (Pos('amt8native', Lowercase(ExtractFileName(V))) = 1);
end;

function TrialFilesMatch: Boolean;
var A, B: String;
begin
  A := ExpandConstant('{#Dir64}\') + OldDll;
  B := ExpandConstant('{#Dir32}\') + OldDll;
  Result := FileExists(A) and FileExists(B) and
    (CompareText(GetSHA256OfFile(A), '3FD965E3D3FABDDF29B3D7286E9CEB9CB82843EE17E69D90AE5DBB1742F8862A') = 0) and
    (CompareText(GetSHA256OfFile(B), '78AFED81DFE0EF12AADBF3A26D9092BA5D8B78987A52D8399BA264C1BA2D2C05') = 0);
end;

function TrialActive: Boolean;
var A, B: String;
begin
  Result := RegQueryStringValue(Root64, Key64, 'midi2', A) and
    RegQueryStringValue(Root32, Key32, 'midi2', B) and
    (CompareText(A, OldDll) = 0) and (CompareText(B, OldDll) = 0) and TrialFilesMatch;
end;


function ConfigureUSB: String;
var Code, Attempt: Integer;
begin
  Result := 'WinUSB setup requires interactive approval. No automatic change was made.';
  if WizardSilent then exit;
#ifdef IsolatedTest
  exit;
#else
  if not USBExtracted then begin
    ExtractTemporaryFile('amt8-usb.exe');
    USBExtracted := True;
  end;
  if not Exec(ExpandConstant('{tmp}\amt8-usb.exe'), 'install', ExpandConstant('{sys}'), SW_HIDE, ewWaitUntilTerminated, Code) then begin
    Result := 'Could not start the USB helper.';
    exit;
  end;
  Log('USB helper returned ' + IntToStr(Code));
  case Code of
    0: begin
      for Attempt := 1 to 15 do begin
        Sleep(1000);
        if Exec(ExpandConstant('{tmp}\check-usb.exe'), '', '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0) then begin
          Result := '';
          exit;
        end;
      end;
      Result := 'WinUSB did not become ready. Reconnect the unit and retry.';
    end;
    30: Result := 'USB identity or driver state is ambiguous, unsupported or changed. Check Device Manager.';
    31: Result := 'Could not prepare a secure recovery location.';
    32: Result := 'USB setup declined. No USB change was made.';
    33: Result := 'Could not back up the existing package. No USB change was made.';
    34: Result := 'Catalog generation or signing failed. No trust or USB change was attempted.';
    35: Result := 'Windows would not allow temporary trust. USB installation was skipped.';
    36: Result := 'Windows could not complete the USB binding. See binding-error.txt in the new recovery folder and setupapi.dev.log.';
    37: Result := 'Windows requires a restart. Restart and run Setup again.';
    38: Result := 'IMPORTANT: could not confirm removal of temporary trust. Check Root and Trusted Publishers against local.cer before retrying.';
    else Result := 'USB helper stopped unexpectedly. Check temporary trust and Device Manager before retrying.';
  end;
  Result := Result + #13#10 + 'Recovery files, if created, are under Program Files\AMT8-USB-Recovery-{GUID}. See the USB recovery guide.';
#endif
end;


function Preflight: String;
var N, Code: Integer; Name: String;
begin
  Result := '';
  Slot := '';
#ifndef IsolatedTest
  if CompareText(ExpandConstant('{app}'), ExpandConstant('{autopf}\AMT8 Native')) <> 0 then begin
    Result := 'Use the default Program Files folder for this system driver.';
    exit;
  end;
#endif
  NeedUSB := False;
#ifdef IsolatedTest
  Code := StrToIntDef(ExpandConstant('{param:Probe|0}'), 14);
#else
  if not Extracted then begin
    ExtractTemporaryFile('check-usb.exe');
    Extracted := True;
  end;
  if not Exec(ExpandConstant('{tmp}\check-usb.exe'), '', '', SW_HIDE, ewWaitUntilTerminated, Code) then
    Result := 'The USB check could not run. Check your security software and download.'
  else
#endif
  case Code of
    0: Result := '';
    10: Result := 'Power on and connect one AMT8 directly to USB, then retry.';
    11: Result := 'Disconnect extra AMT8 units. This version supports one interface.';
    12: NeedUSB := True;
    13: Result := 'No active WinUSB interface was found. Reconnect the AMT8 and check the USB binding.';
    else Result := 'Windows could not enumerate the AMT8. Check Device Manager.';
  end;
  if Result <> '' then exit;
  Upgrade := TrialActive;
  Log('Trial detected: ' + IntToStr(Ord(Upgrade)));
  if Upgrade then Slot := 'midi2';
  for N := 0 to 9 do begin
    Name := SlotName(N);
    if not (Upgrade and (N = 2)) and (NativeExists(Root64, Key64, Name) or NativeExists(Root32, Key32, Name)) then begin
      Result := 'AMT8 Native is already registered. Remove the previous release first. Only the verified matching 0.2 trial can be migrated directly.';
      exit;
    end;
    if (Slot = '') and not RegValueExists(Root64, Key64, Name) and
       not RegValueExists(Root32, Key32, Name) then Slot := Name;
  end;
  if Slot = '' then Result := 'No shared free MIDI slot in midi through midi9. Existing devices have been preserved.';
  if FileExists(ExpandConstant('{#Dir64}\{#Driver}')) or FileExists(ExpandConstant('{#Dir32}\{#Driver}')) then
    Result := 'Driver files already exist. Remove the existing installation or finish a pending restart.';
  if DirExists(ExpandConstant('{app}')) then
    Result := 'The installation directory already exists. Uninstall the previous package or move any leftover files first.';
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := Preflight;
  if (Result = '') and NeedUSB then Result := ConfigureUSB;
  Log('AMT8 preflight: ' + Result + ' Slot: ' + Slot);
end;

procedure ReleaseSlot(Root: Integer; Key, Name: String);
begin
  if not Owned(Root, Key, Name) then exit;
  if Upgrade and (Name = 'midi2') and TrialFilesMatch then begin
    if RegWriteStringValue(Root, Key, Name, OldDll) then exit;
  end;
  if Owned(Root, Key, Name) then
    if not RegDeleteValue(Root, Key, Name) then Log('Could not release ' + Name);
end;

#ifndef IsolatedTest
procedure VerifyPorts;
var Arch, Code: Integer; FileName: String; Failed: Boolean;
begin
  Failed := False;
  for Arch := 1 to 2 do begin
    if Arch = 1 then FileName := 'check-ports32.exe' else FileName := 'check-ports64.exe';
    Code := -1;
    if not ExecAsOriginalUser(ExpandConstant('{app}\') + FileName, '', ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
      Failed := True;
    Log(FileName + ' result ' + IntToStr(Code));
  end;
  if Failed then begin
    WizardForm.FinishedLabel.Caption := 'MIDI registration completed, but Windows did not confirm all ports. Reopen your apps and run both port checks in Program Files\AMT8 Native.';
    SuppressibleMsgBox('Windows did not confirm all 16 MIDI ports in both architectures. Check the guide before use.', mbError, MB_OK, IDOK);
  end;
end;
#endif
procedure RegisterPorts;
begin
  if Upgrade then begin
    if not TrialActive then RaiseException('Trial changed while installing.');

  end else if (Slot = '') or RegValueExists(Root64, Key64, Slot) or RegValueExists(Root32, Key32, Slot) then
    RaiseException('MIDI registrations changed. Please retry.');
  if (CompareText(GetSHA256OfFile(ExpandConstant('{#Dir64}\{#Driver}')), '{#Hash64}') <> 0) or
     (CompareText(GetSHA256OfFile(ExpandConstant('{#Dir32}\{#Driver}')), '{#Hash32}') <> 0) then
    RaiseException('Installed driver files did not pass verification.');
  Registered := True;
  if Upgrade and not SaveStringToFile(ExpandConstant('{app}\previous-02.txt'), 'midi2', False) then
    RaiseException('Could not save the trial rollback marker.');
  if not RegWriteStringValue(Root64, Key64, Slot, Dll) or
     not RegWriteStringValue(Root32, Key32, Slot, Dll) or
     not Owned(Root64, Key64, Slot) or not Owned(Root32, Key32, Slot) then
    RaiseException('Could not register the driver in both Windows MIDI views.');
  Log('AMT8 registered in both views at ' + Slot);
#ifndef IsolatedTest
  VerifyPorts;
#endif
end;

procedure CurStepChanged(Step: TSetupStep);
begin
  if Step = ssPostInstall then begin
    Completed := True;
  end;
end;

procedure DeinitializeSetup;
begin
  if Upgrade and Registered and not Completed then DeleteFile(ExpandConstant('{app}\previous-02.txt'));
  if Registered and not Completed then begin
    ReleaseSlot(Root64, Key64, Slot);
    ReleaseSlot(Root32, Key32, Slot);
  end;
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var N: Integer;
begin
  if Step = usUninstall then begin
    Upgrade := FileExists(ExpandConstant('{app}\previous-02.txt'));
    for N := 0 to 9 do begin
      ReleaseSlot(Root64, Key64, SlotName(N));
      ReleaseSlot(Root32, Key32, SlotName(N));
    end;
  end;
end;
