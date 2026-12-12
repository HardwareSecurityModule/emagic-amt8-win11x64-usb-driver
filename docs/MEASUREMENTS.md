# AMT8 Native 1.0 | Measurements

The following hardware measurements were taken with 0.3.2. Both 1.0 MIDI DLLs are byte-identical to those tested. The release installer has a different name and version.

One Windows 11 x64 PC, AMT8 rev.1 (086A:0001), existing WinUSB binding. These are short tests of a specific system. Results include Windows scheduling and the test source. They do not guarantee deadlines or establish one-way output timing.

## Real DIN cable, OUT 8 to IN 8

Both architectures used the normal Windows MIDI API. A controller probe confirmed the cable before each run. Play sent interleaved note-on, controller and matching note-off events at 500 messages/s. Clock used 120 BPM, 24 ticks per quarter note, with MIDI Start and Stop. Dump added a concurrent 8,192-byte SysEx on the same physical port. All 4,800 channel messages were returned in order, all 960 ticks were counted and both payloads matched exactly. The dumps took 4.127 s and 4.087 s to send.

Round trip measures from just before the send call to entry into the input callback. Interval error measures the absolute difference between consecutive callback spacing and the ideal period (2 ms for play, 20.833 ms for clock). This is the end-to-end jitter measure. It includes delays in the sending program. All numbers below are milliseconds.

| Test | Round trip median | Interval error median | Interval error p95 | Interval error p99 | Worst interval error |
|---|---:|---:|---:|---:|---:|
| x64 notes and CC | 1.729 | 0.119 | 0.896 | 1.615 | 13.633 |
| x86 notes and CC | 1.726 | 0.097 | 0.921 | 1.685 | 15.146 |
| x64 clock | 1.191 | 0.149 | 1.413 | 6.605 | 9.401 |
| x86 clock | 1.198 | 0.113 | 1.351 | 4.566 | 5.622 |
| x64 clock plus dump | 1.199 | 0.153 | 2.425 | 7.071 | 14.678 |
| x86 clock plus dump | 1.205 | 0.143 | 3.928 | 10.050 | 16.039 |

There was one run per cell. One x86 play send began 14.696 ms late. Interval errors reflect the whole path. They cannot all be attributed to the interface. Avoid bulk transfers during critical performance. No high-volume test used a connected synth.

## Why the scheduling changed

The x64 0.3.0 baseline on this cable had a worst clock interval error of 2,720 ms during a dump. Its input was monitored on logical input 1 because startup had discarded the physical port 8 tag. Preserving the tag fixed input routing. In 0.3.1, event notification and allowing clock between packets reduced the worst x64 error to 84 ms, but a deep device queue still added delay. In 0.3.2, smaller bursts, headroom for expected clock and yielding to other ports reduced the worst x64 error to 14.678 ms in this sample. This is a comparison of observed runs, not a repeatability claim. The software-only tests missed the depth of the hardware queue.

## Simulations and compatibility

- Five eight-port runs per architecture. Each combined an 8 KiB dump with 2,202 ordered note and controller events on each of seven other ports. All 154,140 events and ten payloads passed. Worst observed short send call was 8.655 ms. These are simulation results, not physical eight-cable measurements.
- Both architectures passed simulated 64 KiB transfers, malformed data handling, isolation, fan-out, running status, interleaved real-time messages, queue reset and mixed-architecture tests.
- A real Yamaha TX81Z on port 4 replied to one read-only current-voice request with a 101-byte checksum-valid reply received by 32-bit and 64-bit WinMM clients simultaneously.
- The final isolated setup test installed into temporary directories, avoided occupied slots and preserved an intentionally reassigned alias during uninstall. Live 0.3.0 and 0.3.1 uninstall tests restored both prior 0.2 mappings. Final 0.3.2 was installed on that same machine and left active. No clean second PC, final live 0.3.2 uninstall or prolonged live DAW session has been tested.

Raw final results are in [physical.txt](results/physical.txt) and [simulation.txt](results/simulation.txt).
