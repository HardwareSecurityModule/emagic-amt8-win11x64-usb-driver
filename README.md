This is a fully native Windows 11 driver for the emagic amt8 - bringing your old hardware back to life

## AMT8 Native 1.1.1

[Download the Windows 11 x64 installer](https://github.com/HardwareSecurityModule/emagic-amt8-win11x64-usb-driver/releases/download/v1.1.1/AMT8-Native-1.1.1-Windows-x64-Setup.exe) · [Release notes and checksums](https://github.com/HardwareSecurityModule/emagic-amt8-win11x64-usb-driver/releases/tag/v1.1.1)

Use all eight MIDI inputs and outputs from 32-bit and 64-bit Windows applications. Multiple applications in the same Windows session can share the AMT8, including for SysEx. The driver loads inside MIDI applications and communicates directly with the hardware through WinUSB.

On one Windows 11 x64 PC, the installer configured an AMT8 with no USB driver assigned. After a reboot, Ableton Live and TX Editor worked together, and the operator confirmed TX81Z SysEx transfers. See the [hardware test report](docs/hardware-test.md) for the scope and remaining tests.

**Before installing**, read [USB setup and recovery](docs/USB-RECOVERY.txt). The installer is unsigned and retains the word “Experimental” from the tested build. If WinUSB setup is needed, it asks permission to temporarily trust a locally generated signing certificate. Back up your current setup and save your work. Opening the device can reset active notes and controls.


## Install

1. Connect one powered AMT8. Check the physical model. The MIDI driver has been tested with USB 086A:0001. Hardware with PID 0002 remains untested.
2. Close MIDI applications. Uninstall an older packaged preview before updating. The matching 0.2 trial on midi2 is detected and preserved for rollback.
3. Run AMT8-Native-1.1.1-Windows-x64-Setup.exe. Working WinUSB is preserved. If missing, review the optional USB change and temporary trust prompt. The USB package persists independently of MIDI installation and removal.
4. Open your DAW and synth editor. Choose **AMT8-in:1** to **AMT8-in:8** and **AMT8-out:1** to **AMT8-out:8**. The last digit is the physical socket. MIDI channels are selected separately.

To remove the driver, close all MIDI clients. Choose **Settings > Apps > Installed apps > AMT8 Native MIDI Driver > Uninstall**. A verified pre-existing 0.2 trial is restored on systems where it was migrated.

## Timing and limits

Clock can travel between SysEx packets on the same port. Notes and controllers on other outputs get regular access to USB during a dump. Use another output for time-critical playing when sending a bulk message. A channel message inside a single SysEx stream would interrupt that stream. Applications should send large dumps from a separate thread.

The driver uses small bulk packets and reserves headroom before expected clock ticks. It never generates, delays deliberately for quantization, or reconstructs clock ticks. Source scheduling, USB traffic and DIN serialization still matter. Windows does not guarantee real-time scheduling. Read [Measurements](docs/MEASUREMENTS.md) and [Security review](docs/AUDIT.md) before using this release.

The USB protocol does not reliably tag all inbound real-time bytes. These follow the last selected input. Mixed clock sources on different inputs are not supported reliably. The driver supports ordinary short messages and buffered SysEx. F5 and FF are reserved for USB framing. Timestamped WinMM stream playback is not supported. Up to 64 handles are available per process. The first 16 client processes use event notification, with timed polling for additional clients. Close and reopen clients if USB ownership changes or the interface is disconnected.

## Repository layout

| Directory | Contents |
| --- | --- |
| [src/](src/) | WinMM driver, USB discovery, transport and timing |
| [installer/](installer/) | Inno Setup project and separately licensed USB helper |
| [scripts/](scripts/) | Build and packaging scripts |
| [tests/](tests/) | Simulations, stress tests, installer checks and hardware tests |
| [tools/](tools/) | Windows MIDI port checker shipped with the driver |
| [docs/](docs/) | Setup and recovery guides, security review, test reports and raw measurements |


## Build and test

Run these commands from the repository root in 64-bit PowerShell. The release used [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261202) UCRT x86_64 and [Inno Setup 7.1.1 x64](https://github.com/jrsoftware/issrc/releases/tag/is-7_1_1). Set both paths to your local tools. The example compiles the driver and setup, then runs the hardware-free tests.

```powershell
.\scripts\package.ps1 -Tools 'C:\Tools\llvm-mingw\bin' -ISCC 'C:\Tools\Inno\ISCC.exe'
.\tests\suite.ps1
.\tests\timing.ps1
```

For a build without an installer, run `scripts/build.ps1 -Tools C:\Tools\llvm-mingw\bin`. See the [testing guide](docs/TESTING.md) for the full checklist.

Run `tests/test-usb.ps1 -Tools C:\Tools\llvm-mingw\bin` for offline signing, key deletion, catalog, identifier and simulated trust tests. It creates and deletes a disposable user key. The installer is in `dist`. Do not ship `test-output`. Run tests sequentially. The simulation DLL has separate synchronization objects and never opens USB. The native DLL is built independently from the same sources without SIMULATE.

- `tests/test-setup.ps1` simulates USB states. It runs the isolated installer against temporary per-user keys and folders. It checks existing slot conflicts and uninstall ownership. No real MIDI mapping changes.
- `out\x86_64\check-usb.exe` reports interface discovery. Run either build of `winmm-check.exe` without arguments to check real WinMM enumeration without sending data.
- **Dedicated cable only.** Disconnect other gear from port 8, wire OUT 8 directly to IN 8, close other MIDI clients and run `out\x86_64\physical-clock.exe --cable-out8-to-in8 check`. A successful probe is required for each mode. Replace check with clock, dump or play for real MIDI clock, clock plus 8 KiB SysEx, or paired notes and CCs. These modes transmit real messages.
- **TX81Z only.** With the unit on port 4 receiving on channel 5, `tests/windows-pair.ps1` requests the current voice and validates both callbacks. The direct DLL equivalent is `tests/pair-test.ps1 -Hardware`. Do not use on other instruments.

## Credits

Apache-2.0 for the MIDI driver and installer. The separate USB helper includes modified [libwdi 1.5.1](https://github.com/pbatard/libwdi/tree/9b23b82a2dd1cbffc16d46c212f92c6bf8c0c602) under LGPL-3.0-or-later. Source and licenses are bundled. Independent community project with no vendor affiliation. Thanks to darkcoder2000 for documenting the AMT8 USB protocol. Setup was built with [Inno Setup](https://jrsoftware.org/).
