# SPDX-License-Identifier: Apache-2.0
# Run as a standalone process. No notes, requests or SysEx are transmitted.
param([string]$Port = 'Unitor Port 4')
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class Amt8InputProbe {
    [DllImport("winmm.dll")] static extern int midiInGetNumDevs();
    [DllImport("winmm.dll")] static extern int midiInGetDevCapsW(IntPtr id, [Out] byte[] caps, int size);
    [DllImport("winmm.dll")] static extern int midiInOpen(out IntPtr h, int id, IntPtr cb, IntPtr data, int flags);
    [DllImport("winmm.dll")] static extern int midiInPrepareHeader(IntPtr h, IntPtr p, int size);
    [DllImport("winmm.dll")] static extern int midiInAddBuffer(IntPtr h, IntPtr p, int size);
    [DllImport("winmm.dll")] static extern int midiInStart(IntPtr h);
    [DllImport("winmm.dll")] static extern int midiInReset(IntPtr h);
    [DllImport("winmm.dll")] static extern int midiInUnprepareHeader(IntPtr h, IntPtr p, int size);
    [DllImport("winmm.dll")] static extern int midiInClose(IntPtr h);

    static void Check(string step, int status) {
        if (status != 0) throw new Exception(step + " failed, WinMM " + status);
    }
    public static void Run(string name) {
        int id = -1;
        for (int i = 0; i < midiInGetNumDevs(); i++) {
            byte[] caps = new byte[76];
            if (midiInGetDevCapsW((IntPtr)i, caps, caps.Length) != 0) continue;
            if (Encoding.Unicode.GetString(caps, 8, 64).TrimEnd('\0') != name) continue;
            if (id != -1) throw new Exception("Duplicate input name " + name);
            id = i;
        }
        if (id == -1) throw new Exception("Missing MIDI input " + name);
        IntPtr h;
        Check("midiInOpen", midiInOpen(out h, id, IntPtr.Zero, IntPtr.Zero, 0));
        int size = IntPtr.Size == 8 ? 120 : 64; // packed WinMM MIDIHDR
        IntPtr header = Marshal.AllocHGlobal(size);
        IntPtr data = Marshal.AllocHGlobal(4096);
        bool prepared = false;
        try {
            Marshal.Copy(new byte[size], 0, header, size);
            Marshal.WriteIntPtr(header, data);
            Marshal.WriteInt32(header, IntPtr.Size, 4096);
            Check("midiInPrepareHeader", midiInPrepareHeader(h, header, size));
            prepared = true;
            Check("midiInAddBuffer", midiInAddBuffer(h, header, size));
            Check("midiInStart", midiInStart(h));
        } finally {
            int reset = midiInReset(h);
            int release = prepared ? midiInUnprepareHeader(h, header, size) : 0;
            int close = midiInClose(h);
            if (release == 0) {
                Marshal.FreeHGlobal(data);
                Marshal.FreeHGlobal(header);
            }
            Check("midiInReset", reset);
            Check("midiInUnprepareHeader", release);
            Check("midiInClose", close);
        }
    }
}
"@
[Amt8InputProbe]::Run($Port)
Write-Output "PASS - $Port accepted a 4096-byte SysEx buffer. Verify a real dump separately."
