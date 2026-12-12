# AMT8 Native 1.1.1 experimental hardware test
Windows 11 x64 build 26300.10248, one Emagic AMT8 (086A:0001).
This is an existing studio PC with a previous MIDI trial, not a clean Windows installation.

- Exported Taikoro 1.0.2.0 and verified both package files by SHA-256 and catalog signature.
- Removed the AMT8-specific package. The device initially remained stopped.
- Rediscovered the AMT8 after removing the stopped node and scanning its parent. Windows reported Code 28 with no matching driver. USB probe returned 12. The helper accepted the unbound device in a read-only preflight.
- Both previous 0.2 MIDI trial DLL hashes match the migration allowlist.

## First on-device attempt
1.1 failed at SetupCopyOEMInf with 0xE000024B. Neither machine store retained the temporary certificate. Windows SetupVerifyInfFile returned 0x800B0100 for the original signed package and for a version-2 catalog with only a SHA-256 member.
1.1.1 adds the legacy lookup alongside SHA-256 in a version-2 catalog. The catalog signature remains SHA-256. Offline SetupVerifyInfFile now reports 0x800B0109 (untrusted test root). Isolated installer tests passed.

## Successful 1.1.1 installation on 12 December 2026

Starting from Code 28, the interactive installer configured the device with the AMT8 Native Community package. Windows reported WinUSB with device problem code 0. The driver discovery tool found one active AMT8 interface. Both Windows MIDI registry views reference AMT8Native111.dll.

The 32-bit and 64-bit WinMM checks each returned success and listed AMT8-in:1 through AMT8-in:8 and AMT8-out:1 through AMT8-out:8. These checks enumerate ports without transmitting MIDI. The operator reported successfully using Ableton Live and TX Editor simultaneously.

The successful installation's temporary certificate was absent from both the Local Machine Root and Trusted Publishers stores after setup.

## Post-reboot verification

After a Windows reboot on 12 December 2026, the operator reported that Ableton Live and TX Editor continued to work simultaneously and that TX81Z SysEx transfers worked. Windows reported problem code 0 for the AMT8 Native Community WinUSB device. Both WinMM checks again enumerated all eight inputs and eight outputs. The installed 32-bit and 64-bit DLLs matched the local build by SHA-256. No AMT8 Native local signing certificates were found in either machine trust store.

## Scope

One physical AMT8 on an existing Windows installation was tested. The operator verified the application and SysEx results. No post-reboot MIDI traffic was captured independently. Fresh Windows installation, PID 0002, USB unplug and reconnect, interrupted installation, automatic replacement of an existing OEM driver and manual USB rollback remain unverified in this run.
