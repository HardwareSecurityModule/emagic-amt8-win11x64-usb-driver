# Emagic AMT8 SysEx on Windows 11

Use Ableton Live and a hardware synth editor on the same AMT8 ports. This community setup uses [darkcoder2000's emagic-bridge](https://github.com/darkcoder2000/amt8-unitor8-windows) with Windows MIDI Services. It can reuse an existing WinUSB binding from the taikoro.tech AMT8 package.

**Already using the bridge?** Keep your working setup. Only one bridge can own the USB interface. These scripts are intended for a fresh setup.

```text
Ableton Live + TX81Z Programmer + other MIDI applications
                        |
                Unitor Port 1-8       select these in apps
                        |
             Windows MIDI Services
                        |
               Unitor Bridge 1-8      reserved for the bridge
                        |
                emagic-bridge
                        |
                  WinUSB / AMT8
```

## Before you start

- Use a single powered AMT8 and Windows 11 x64, 25H2 or later with Windows MIDI Services enabled. The scripts expect English MIDI console output. Run them in **64-bit Windows PowerShell 5.1** as your regular user.
- Close MIDI apps and note their port assignments. An existing WinUSB binding must be working. If you need to set up USB first, see the [upstream hardware and driver guide](https://github.com/darkcoder2000/amt8-unitor8-windows#setup-once-from-source). Skip driver replacement if WinUSB already works.
- Install the x64 **Tools** package from [Microsoft Windows MIDI Services releases](https://github.com/microsoft/MIDI/releases). We used [in-box Preview 16](https://github.com/microsoft/MIDI/releases/tag/inbox-preview-16). Follow any required restart prompt. No additional preview transports are needed for this setup.
- [Download this repository](https://github.com/HardwareSecurityModule/emagic-amt8-win11-sysex/archive/refs/heads/main.zip), extract it and open PowerShell in the folder containing `AMT8.ps1`. Review the scripts before running. If Windows marks them as downloaded, use Properties > Unblock on individual files you trust, subject to your organization's policy.

### Optional personal backup

For an existing taikoro.tech installation in its default folder, keep your original installer and run the following. Replace the example path with your own installer, or omit the entire `-Installer` argument to copy only the installed files.

```powershell
.\Backup-AMT8.ps1 -Installer "$HOME\Downloads\AMT8_MIDI_Driver_Setup_v1.0.2.0.exe"
```

The script copies both driver DLLs, the package directory and optionally the installer into a dated folder in Documents. It checks each copy with SHA-256 and writes `verified.csv` on success. This is a file backup only. Keep it private. Use the vendor installer for driver recovery.

## Install and run

```powershell
.\AMT8.ps1 Check
.\AMT8.ps1 Install
.\AMT8.ps1 Start
```

Check confirms the device, MIDI API mode and existing loopbacks. Install downloads [emagic-bridge v1.0.0 for x64](https://github.com/darkcoder2000/amt8-unitor8-windows/releases/tag/v1.0.0), verifies pinned SHA-256 hashes for both the ZIP and executable, then copies the executable, a product ID config and launcher to `%LOCALAPPDATA%\Emagic-AMT8-SysEx`. The staging folder in TEMP can be removed after installation. For an offline install use `.\AMT8.ps1 Install -Archive .\emagic-bridge-1.0.0-win-x64.zip` instead of Install.

Start creates missing temporary loopback pairs, then opens the AMT8 in the background. Wait for **AMT8 online** before launching your DAW. The scripts leave existing driver files, registry mappings and application settings alone.

| Application | Input | Output |
| --- | --- | --- |
| Ableton Live | Unitor Port 1-8 as needed | Unitor Port 1-8 as needed |
| TX81Z Programmer on physical port 4 | Unitor Port 4 | Unitor Port 4 |

Leave **Unitor Bridge** endpoints and the old **AMT8 MIDI** ports disabled in applications while using the bridge. Match the editor's MIDI channels to your synth. Avoid echoing incoming MIDI back to its source.

## Check SysEx

```powershell
.\Test-SysEx.ps1 -Port "Unitor Port 4"
& "$env:WINDIR\SysWOW64\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -File .\Test-SysEx.ps1 -Port "Unitor Port 4"
```

The first command tests the current process architecture. The second runs the same test in 32-bit PowerShell for older editors. Each queues a 4096-byte input buffer without transmitting MIDI. A pass confirms API support. For a full test, use the editor to request a single voice from the synth with both MIDI cables connected. Save any unsaved editor work first. Avoid writing patches during testing.

## Start automatically at sign-in

```powershell
.\AMT8.ps1 EnableStartup
```

This creates a per-user Startup shortcut called **Emagic AMT8 SysEx**. It waits eight seconds after launch and starts the bridge alone. Power on the AMT8 before signing in. If it was off, run Start when connected. Loopbacks are recreated as needed. Startup does not launch the editor or DAW.

## Troubleshooting and rollback

| Symptom | What to check |
| --- | --- |
| Notes work but opening the input fails | Check for an old AMT8 MIDI input selection. WinMM 8 at midiInAddBuffer means the driver rejected the SysEx receive buffer. |
| USB busy or bridge waiting | Close other clients of the original ports. Run Stop, then Start. Check the latest session log in the install folder. |
| Missing ports after a service restart | Close MIDI apps, Stop and Start the bridge, then reopen apps. Check startup-errors.log if automatic launch failed. |
| Name conflict | Inspect `midi loopback list`. Resolve conflicting pair names manually. The script preserves existing pairs. |
| Hash mismatch | Stop and check the release version and source. Use the original v1.0.0 release archive. |

Close MIDI apps, then use only the actions you need from your extracted repository folder.

```powershell
.\AMT8.ps1 DisableStartup
.\AMT8.ps1 Stop
.\AMT8.ps1 Uninstall
```

Stop releases the device. You can then reopen your previous MIDI setup with its original ports. Uninstall also stops the bridge, removes its Startup shortcut and deletes the installed launcher, bridge executable and JSON config. It leaves logs, MIDI Tools and driver packages in place. Temporary pairs disappear when the MIDI service restarts or Windows reboots. Move the remaining install folder aside before reinstalling.

## Evidence and limitations

On one AMT8 rev.1 (USB 086A:0001) running Windows 11 26H2 build 26300, taikoro.tech v1.0.2.0 accepted ordinary MIDI but returned WinMM error 8 when queuing 4 KB and 64 KB SysEx receive buffers. The same 4 KB test passed through a MOTU Express 128. The bridge reused the existing WinUSB binding.

With the original local launcher, all eight bridge ports opened. A Yamaha TX81Z on port 4 returned a 101-byte voice dump with a valid checksum. The user confirmed Ableton Live and TX81Z Programmer worked together after reboot. The public scripts were checked separately with an isolated install and both 32-bit and 64-bit buffer tests. Only port 4 was tested end to end. Product ID 0002 is recognized but untested here.

Run `.\Tests.ps1` for offline parser and port detection checks. For bug reports include Windows build, Tools version, AMT8 PID, failing command and error. Redact personal paths and USB instance IDs. Keep backups and patch data private.

## Credits and license

[Apache License 2.0](LICENSE) covers the original scripts and documentation in this repository. The USB protocol implementation and bridge are the work of [darkcoder2000](https://github.com/darkcoder2000/amt8-unitor8-windows). The bridge, Microsoft tools and vendor drivers are distributed separately by their respective authors and are outside this license. This independent project has no vendor affiliation.
