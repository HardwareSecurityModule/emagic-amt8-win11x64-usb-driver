# Historical review of 1.0 only
The experimental 1.1.1 helper, USB changes and new installer steps are outside this review. See USB-RECOVERY.txt and TESTING.md.

# AMT8 Native 1.0 | Security and reliability review

## Scope and decision

This is a maintainer review of the C sources, installer script and build outputs on Windows 11 x64. This review covers the 0.3.2 driver code packaged for 1.0. Release metadata and installer file names were updated. The binaries are unsigned. No certificate, independent audit, Windows certification or guarantee of safety is implied. Publish only after reviewing these limits and accepting the risks.

The driver executes inside MIDI applications. The relevant boundaries are the client application, the shared objects used by clients in the same interactive logon, the WinUSB device and the administrator-level installer. The driver does not add a Windows service or startup program. The installer has no download step.

## Findings and changes

| Area | Change and verification | Residual limitation |
| --- | --- | --- |
| Installer ownership | Require Windows x64, check one matching WinUSB interface, check the two MIDI registry views, use a common free slot, constrain the destination and hash-check both DLLs. Only migrate the recognized original 0.2 trial when registered in both views with matching hashes. | Installed files and the registry remain under administrator control. Test rollback on each supported Windows revision. |
| Removal | Remove only registrations still pointing to the version-specific DLL. An isolated install test deliberately reassigned one slot before uninstall and verified it survived. | Close MIDI apps before changing releases. Loaded DLLs may require a restart. |
| Shared transport | Session-local names include the authentication ID. An explicit access list grants the current user access. Object ownership is checked. No application pointers are shared. Packet lengths are bounded before use. | Apps in the same logon are trusted. They can interfere with MIDI delivery. Do not run untrusted software alongside sensitive MIDI sessions or elevate the DAW. |
| Input and buffers | Check input capacity and header flags, process packets in order, clear incomplete input after a stream discontinuity and report malformed SysEx. Verified callback delivery, reset, 4 KiB boundaries and a 64 KiB simulated transfer. | A client is responsible for valid memory, retaining prepared headers until returned and promptly requeuing them. Slow consumers and USB failure may cause drops. |
| Timing | Bounded per-port output pacing, per-packet USB access, real-time interleaving, four outstanding reads and event-driven delivery. | Large sends are synchronous for the caller. A busy application thread cannot generate clock until it runs again. Timing is subject to USB, firmware, Windows scheduling and the MIDI wire. |
| Startup routing | Preserve the last input selector while discarding initialization traffic. Physical loopback revealed this problem on port 8. | Unlabeled real-time input follows the last tagged input. Concurrent multi-input clock routing cannot be inferred reliably from untagged bytes. |
| Dependencies | Inspected PE imports and exports. Both architectures import Windows APIs and the Windows runtime. Enabled ASLR, NX, stack protection and fortified compilation. Ran Clang static analysis in both target modes. | No diagnostics from the reviewed static checks does not establish absence of defects. The prebuilt compiler and installer generator are supply-chain dependencies. |

## Release checklist

- Rebuild from a reviewed source tree with pinned tools. Keep the isolated test installer and machine-specific logs out of the release.
- Verify the driver exports, architecture, hashes and signatures. Hashes verify file identity only when obtained from a trusted source. Sign the DLLs before compiling Setup, then sign the installer and regenerate release hashes before a signed distribution.
- Test a clean Windows installation, a second WinUSB binding, PID 0002, prolonged full-duplex operation, suspend/resume, cable removal, and the USB owner exiting during traffic. Those scenarios remain unqualified.
- Existing Windows MIDI software may enumerate all drivers. Do not use a live instrument for stress testing. Keep a recovery copy of any previous setup.

## References

[Windows file mapping security](https://learn.microsoft.com/en-us/windows/win32/memory/file-mapping-security-and-access-rights), [Windows wait semantics](https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-waitformultipleobjects), [WinUSB discovery](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/automatic-installation-of-winusb), [Inno Setup](https://jrsoftware.org/).



