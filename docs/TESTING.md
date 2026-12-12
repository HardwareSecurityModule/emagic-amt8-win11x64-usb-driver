# AMT8 Native 1.1.1 validation

## Offline
- From the repository root, run scripts/package.ps1 with LLVM-MinGW and Inno Setup. Use tests/test-setup.ps1 to exercise per-user registration, uninstall ownership, slot conflicts and blocked USB states. It excludes the USB installer and uses simulated probe codes.
- Run tests/test-usb.ps1 to build the separate offline test executable. It checks both INF files, their SHA-256 catalog entries, signature integrity, private key deletion and cleanup with memory stores after a simulated first or second store failure, a device binding failure and success. This does not validate Windows driver policy.
- Compare both MIDI DLL hashes to the original 1.0 build. The 1.0 audit and measurements apply to that original implementation only.

## Additional validation checklist
Use a disposable Windows 11 x64 test machine with a physical AMT8 and recovery media. Save a baseline of driver packages, device instance, MIDI ports, and machine Root and Trusted Publishers thumbprints. Leave normal security settings enabled.

1. Test without a device, with two devices, and with working WinUSB. Confirm no trust or USB package changes. Confirm silent mode refuses a missing binding.
2. Test an unconfigured AMT8. Decline at the USB prompt and compare the baseline. Repeat with approval. Confirm the package matches only the chosen ID, WinUSB starts and no new certificate remains in either machine store. Check after restart and reconnection.
3. Repeat with a replaceable third-party package. Confirm previous.txt and the exported package are usable. Check the failure path when export is denied. Test recovery using USB-RECOVERY.txt, verifying the original INF, service and operation. Check an interrupted install on a disposable snapshot.
4. Confirm both installed port checkers report eight inputs and eight outputs. Recheck multi-app MIDI and TX81Z SysEx. Run the dedicated port 8 timing tests only with an isolated loopback cable.
5. Uninstall and verify ownership and recovery. USB rollback is separate and manual. Keep both the backup and a copy of the original installer.

No physical USB replacement, system certificate trust change or clean-machine installation is covered by the offline test suite.
