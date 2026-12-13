This is a fully native Windows 11 driver for the emagic amt8 - bringing your old hardware back to life

## AMT8 Native 2.0.0 | Rust driver for Windows 11 x64

Use eight inputs and eight outputs from 32-bit and 64-bit WinMM applications in the same Windows logon. The driver loads inside each application. An elected owner handles WinUSB requests. Other clients share the device through Windows file mappings, mutexes and events.

**[Download the 2.0.0 installer](https://github.com/HardwareSecurityModule/emagic-amt8-win11x64-usb-driver/releases/download/v2.0.0/AMT8-Native-2.0.0-Windows-x64-Setup.exe)** · [Release notes and checksums](https://github.com/HardwareSecurityModule/emagic-amt8-win11x64-usb-driver/releases/tag/v2.0.0) · [Previous 1.1.1 release](https://github.com/HardwareSecurityModule/emagic-amt8-win11x64-usb-driver/releases/tag/v1.1.1)

Both WinMM driver DLLs have been rewritten in **Rust**. Version 2.0 adds Windows multimedia scheduling for the driver workers, handles long sessions and delayed replies, and verifies driver backups before USB replacement. The installer is unsigned. Close MIDI apps and remove previous packaged versions before installing. See [installation and limits](#installation-and-limits).

### Tested on Windows 11

All **36 automated cases passed**. The eight-port simulation delivered 192,000 ordered notes and controller messages across the two builds. Physical port 8 loopback returned 9,600 notes and controller messages and 960 standalone clock ticks on the release build. Studio testing included Ableton Live and TX81Z Edit running together with SysEx.

See the [test report and timing comparisons](docs/2.0-results.md), [validation guide](docs/TESTING.md) and [security and code quality review](docs/AUDIT-2.0.0.md). Timing improved in most measurements, with occasional sender delays still visible.

### Driver design

- [src/lib.rs](src/lib.rs) implements the three WinMM exports, client lifecycle, packed header handling, SysEx queues and callbacks. The driver releases its state lock before invoking applications.
- [src/midi.rs](src/midi.rs) contains the safe, allocation-free MIDI parser, AMT8 routing and scheduling rules.
- [src/ipc.rs](src/ipc.rs) defines the fixed-width cross-process layout and restricts named objects to the current user and logon. Client processes within a logon must trust each other.
- [src/transport.rs](src/transport.rs) coordinates ownership, fanout, packet ordering and clock priority. [src/usb.rs](src/usb.rs) discovers the USB interface and manages asynchronous WinUSB requests.
- The driver DLLs are Rust. The independent WinMM test clients, port checker, installer USB probe and optional local signing helper remain C. The installer is built with Inno Setup.

### Build on Windows 11 x64

Use 64-bit PowerShell 7, Rust with Cargo (tested on 1.100.1), LLVM-MinGW UCRT and Inno Setup 7.1.1 x64. Install the i686-pc-windows-gnullvm and x86_64-pc-windows-gnullvm Rust targets. With rustup, run the following from the repository root.

```powershell
rustup target add i686-pc-windows-gnullvm x86_64-pc-windows-gnullvm
$tools = 'C:\Tools\llvm-mingw\bin'
.\scripts\package.ps1 -Tools $tools -ISCC 'C:\Tools\Inno\ISCC.exe'
.\tests\run.ps1 -Tools $tools -Installer
```

For DLLs and harnesses only, run `.\scripts\build.ps1 -Tools $tools`. Cargo uses the committed lockfile. The first build needs access to crates.io or a populated Cargo cache. Check `out/` for binaries, `test-output/` for isolated test files and `dist/` for the installer. Never register the simulation DLL.

### Installation and limits

Back up studio settings. Read [Getting started](docs/Getting%20started.txt) and [USB setup and recovery](docs/USB-RECOVERY.txt). Close MIDI applications, including background MIDI clients. Remove any previous packaged AMT8 Native version before installing. Keep the current WinUSB association if working. Setup does not support running two driver generations on the same device. Opening an AMT8 can reset active notes.

Use **AMT8-in:1** through **AMT8-in:8** and **AMT8-out:1** through **AMT8-out:8**. Supports one physical AMT8 and up to 64 client handles per process. The first 16 receiving processes use event notifications. Further processes poll. The USB protocol can associate incoming real-time bytes with the last selected input, so avoid multiple clock sources. F5 and FF are reserved for framing. Timestamped WinMM streams are unsupported. Send large SysEx messages on a separate thread and keep time-sensitive notes and CC on another output. Windows scheduling and MIDI serialization affect timing.

The [Rust audit and follow-up](docs/AUDIT-2.0.0.md) describe the 2.0.0 release checks and outstanding risks.

The [earlier C review](docs/AUDIT.md), [1.x measurements](docs/MEASUREMENTS.md) and [1.1.1 hardware report](docs/hardware-test.md) are historical. They do not cover this Rust implementation.


## Credits

Apache-2.0 for the MIDI driver and installer. The separate USB helper includes modified [libwdi 1.5.1](https://github.com/pbatard/libwdi/tree/9b23b82a2dd1cbffc16d46c212f92c6bf8c0c602) under LGPL-3.0-or-later. Source and licenses are bundled. Independent community project with no vendor affiliation. Thanks to darkcoder2000 for documenting the AMT8 USB protocol. Setup was built with [Inno Setup](https://jrsoftware.org/).
