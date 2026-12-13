# Validation guide for AMT8 Native 2.0.0

Run the commands from the repository root using PowerShell 7 x64 after following the [build instructions](../README.md). Run one suite at a time. The simulation has separate named objects from the native driver and no WinUSB import. Tests that transmit to hardware are separate commands.

## Automated suite

```powershell
.\tests\run.ps1
.\tests\run.ps1 -Rounds 50 -TimingRounds 5 -Installer
```

The default runs five mixed-load rounds per architecture and three timing rounds per scenario. A run fails on a nonzero process exit or timeout. Each unique directory under test-output contains JSON case results, stderr and stdout including interval errors and sender delays in microseconds. Specify -Tools for a custom LLVM-MinGW bin directory. -Installer requires a package build and runs isolated per-user install and removal plus offline USB catalog tests. The latter create and delete a disposable user signing key. They never add system trust.

| Check | What is verified |
| --- | --- |
| Rust unit tests | Two million deterministic parser candidates against an independent translation of the 1.1.1 short-message logic. 1,929,701 apply after excluding SysEx start and realtime bytes. Separate tests exercise those bytes, status lengths, rollover, routing and pacing. |
| C contracts | DLL exports, version, exact port names, short capability reads, 64 simultaneous handles, rejection of a 65th, stale handles, callback requeue, partial buffers, stop, all-channel reset, 25 repeated client lifecycles and process handle counts. |
| Loopback | Fanout, port isolation, 64 KiB payload, malformed SysEx, system realtime, running status and buffer ownership. |
| Client pairs | Different bitnesses in both directions with a shared 101-byte payload. Recovery cases exit the simulator owner without closing handles, then check delivery by the survivor. |
| Stress | Every round uses eight ports, seven concurrent ordered note/CC streams, an 8 KiB dump and 96 clock ticks interleaved on the dump port. Every payload and count must match. |
| Timing | 240 ticks at 120 BPM per case with and without an 8 KiB transfer. Report sender lateness, send duration, callback latency and interval error separately. |

Do not infer a latency guarantee from a passing result. The runner enforces message integrity and completion deadlines. It reports timing distributions for comparison on a controlled machine. An unusually long delay warrants investigation even when no message is lost.

## Dedicated hardware loopback

Only run with a direct AMT8 OUT 8 to IN 8 cable, one powered AMT8, no synth or external routing on that cable and no active MIDI clients. Initialisation can reset notes on other ports. Do not open other MIDI apps during the run.

```powershell
.\tests\loopback.ps1 -CableOut8ToIn8 -Rounds 2
```

This loads the two **unregistered** Rust hardware DLLs in turn. It checks for active 1.x and 2.x driver mappings in the current logon and verifies the port name and driver version. It sends a controller probe before each workload. It stops on an unexpected echo count, failed call, data mismatch or missing message. Logs go under out/loopback-*.log. It never changes driver registration. The separate physical-clock.exe program instead uses the registered Windows driver, which may be an older version.

## Still required for release confidence

Test the actual installed build with Ableton Live and TX81Z Edit, simultaneous SysEx, restart, reconnect, last-client exit, uninstall and restoration. Use a disposable test machine for fresh USB association, interrupted installation and backup recovery. Check both trust stores after USB changes. Confirm timing with sustained workloads and extra devices before claiming improvement. Test PID 0002 on matching hardware. The existing port 4 voice request utilities depend on specific TX81Z wiring and receive channel and are excluded from automated runs.
