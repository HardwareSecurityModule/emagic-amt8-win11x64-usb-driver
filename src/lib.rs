// SPDX-License-Identifier: Apache-2.0
//! Native WinMM driver. WinMM owns all callback and MIDIHDR storage.
mod ipc;
mod midi;
mod transport;
#[cfg(not(feature = "simulation"))]
mod usb;
use midi::{Event, Parser};
use std::{
    mem::{offset_of, size_of},
    ptr,
    sync::{Arc, Mutex, MutexGuard},
};
use transport::Transport;
use windows_sys::Win32::Media::{Audio::*, Multimedia::*, *};
const VERSION: u32 = 0x0200;
const LIMIT: usize = 64;
#[derive(Default)]
struct Client {
    id: usize,
    port: usize,
    input: bool,
    started: bool,
    closing: bool,
    refs: u32,
    callback: usize,
    device: usize,
    context: usize,
    flags: u32,
    origin: u32,
    boundary: Option<u32>,
    first: u32,
    head: usize,
    tail: usize,
    parser: Parser,
}
struct Clients {
    slots: [Client; LIMIT],
    serial: usize,
    transport: Option<Arc<Transport>>,
}
static STATE: std::sync::LazyLock<Mutex<Clients>> = std::sync::LazyLock::new(|| {
    Mutex::new(Clients {
        slots: std::array::from_fn(|_| Client::default()),
        serial: 0,
        transport: None,
    })
});
static LIFETIME: Mutex<()> = Mutex::new(());
type Lock = MutexGuard<'static, Clients>;
fn lock() -> Lock {
    STATE.lock().unwrap_or_else(|e| e.into_inner())
}
fn callback(mut state: Lock, i: usize, kind: u32, a: usize, b: usize) -> Lock {
    let c = &mut state.slots[i];
    if c.callback == 0 {
        return state;
    }
    let (f, flags, dev, ctx) = (c.callback, c.flags, c.device, c.context);
    c.refs += 1;
    drop(state);
    // A client cannot close while references exist. The callback can reenter.
    unsafe {
        DriverCallback(f, flags, dev as HDRVR, kind, ctx, a, b);
    }
    let mut state = lock();
    state.slots[i].refs -= 1;
    state
}
// Caller-supplied headers may have only the legacy prefix, with alignment 1.
// Never construct a reference to a full MIDIHDR or retain a slice across callbacks.
fn check(h: *mut MIDIHDR, size: usize) -> u32 {
    if h.is_null() || size < offset_of!(MIDIHDR, dwOffset) {
        return MMSYSERR_INVALPARAM;
    }
    unsafe {
        if (*h).lpData.is_null()
            || (*h).dwBufferLength == 0
            || (*h).dwBufferLength as usize > isize::MAX as usize
        {
            return MMSYSERR_INVALPARAM;
        }
        if (*h).dwFlags & MHDR_INQUEUE != 0 {
            return MIDIERR_STILLPLAYING;
        }
    }
    0
}
fn done(h: *mut MIDIHDR) {
    unsafe {
        (*h).dwFlags = ((*h).dwFlags & !MHDR_INQUEUE) | MHDR_DONE;
    }
}
fn finish(mut state: Lock, i: usize, kind: u32) -> Lock {
    let c = &mut state.slots[i];
    let h = c.head as *mut MIDIHDR;
    if h.is_null() {
        return state;
    }
    let time = c.first;
    unsafe {
        c.head = (*h).lpNext as usize;
        (*h).lpNext = ptr::null_mut();
    }
    if c.head == 0 {
        c.tail = 0
    }
    done(h);
    callback(state, i, kind, h as usize, time as usize)
}
fn partial(c: &Client) -> bool {
    c.head != 0 && unsafe { (*(c.head as *mut MIDIHDR)).dwBytesRecorded != 0 }
}
fn reset(mut state: Lock, i: usize, all: bool) {
    let c = &mut state.slots[i];
    c.started = false;
    c.parser = Parser::default();
    if !all {
        if partial(c) {
            drop(finish(state, i, MM_MIM_LONGDATA))
        }
        return;
    }
    // Detach before callbacks. Requeued headers belong to the next start.
    let mut h = c.head as *mut MIDIHDR;
    let first = c.first;
    c.head = 0;
    c.tail = 0;
    while !h.is_null() {
        let next = unsafe { (*h).lpNext };
        let t = if unsafe { (*h).dwBytesRecorded } == 0 {
            0
        } else {
            first
        };
        unsafe { (*h).lpNext = ptr::null_mut() };
        done(h);
        state = callback(state, i, MM_MIM_LONGDATA, h as usize, t as usize);
        h = next;
    }
}
fn discontinuity() {
    let mut s = lock();
    for i in 0..LIMIT {
        let c = &mut s.slots[i];
        if !c.started {
            continue;
        }
        c.parser = Parser::default();
        if partial(c) {
            s = finish(s, i, MM_MIM_LONGERROR)
        }
    }
}
// Compare sequence numbers only until the reader catches up to START.
fn input_time(c: &mut Client, seq: u32, stamp: u32) -> Option<u32> {
    if let Some(start) = c.boundary {
        if seq.wrapping_sub(start) > i32::MAX as u32 {
            return None;
        }
        c.boundary = None;
    }
    Some(stamp.wrapping_sub(c.origin))
}
fn receive(port: u8, b: u8, stamp: u32, seq: u32) {
    let mut s = lock();
    for i in 0..LIMIT {
        let c = &mut s.slots[i];
        if !c.started {
            continue;
        }
        let Some(t) = input_time(c, seq, stamp) else {
            continue;
        };
        if c.port != port as usize {
            continue;
        }
        let mut event = c.parser.step(b, t);
        if event == Event::Interrupted {
            if partial(c) {
                s = finish(s, i, MM_MIM_LONGERROR)
            }
            if !s.slots[i].started {
                continue;
            }
            event = s.slots[i].parser.step(b, t);
        }
        match event {
            Event::Short(msg, time) => s = callback(s, i, MM_MIM_DATA, msg as usize, time as usize),
            Event::Long(byte, last) => {
                let c = &mut s.slots[i];
                let h = c.head as *mut MIDIHDR;
                if h.is_null() {
                    c.parser.discard();
                    continue;
                }
                // Only queued, prepared headers are consumed under STATE.
                unsafe {
                    let used = (*h).dwBytesRecorded;
                    if (*h).lpData.is_null() || used >= (*h).dwBufferLength {
                        c.parser.discard();
                        s = finish(s, i, MM_MIM_LONGERROR);
                        continue;
                    }
                    if used == 0 {
                        c.first = t
                    }
                    (*h).lpData.add(used as usize).write(byte);
                    (*h).dwBytesRecorded = used + 1;
                    if last || used + 1 == (*h).dwBufferLength {
                        s = finish(s, i, MM_MIM_LONGDATA)
                    }
                }
            }
            _ => (),
        }
    }
}
fn open(port: usize, input: bool, user: usize, a: usize, flags: u32) -> u32 {
    if user == 0 || a == 0 {
        return MMSYSERR_INVALPARAM;
    }
    if flags & MIDI_IO_STATUS != 0 && !input {
        return MMSYSERR_NOTSUPPORTED;
    }
    let gate = LIFETIME.lock().unwrap_or_else(|e| e.into_inner());
    let mut state = lock();
    let Some(i) = state.slots.iter().position(|c| c.id == 0) else {
        return MMSYSERR_ALLOCATED;
    };
    if state.transport.is_none() {
        drop(state);
        let Some(t) = Transport::start() else {
            return MMSYSERR_NODRIVER;
        };
        state = lock();
        state.transport = Some(t);
    }
    loop {
        state.serial = state.serial.wrapping_add(1);
        if state.serial != 0 && !state.slots.iter().any(|c| c.id == state.serial) {
            break;
        }
    }
    let id = state.serial;
    // First three machine words of the packed MIDIOPENDESC.
    let [device, callback_fn, context] = unsafe { (a as *const [usize; 3]).read_unaligned() };
    state.slots[i] = Client {
        id,
        port,
        input,
        device,
        callback: callback_fn,
        context,
        flags: (flags >> 16) & DCB_TYPEMASK,
        ..Client::default()
    };
    unsafe { (user as *mut usize).write_unaligned(id) }
    drop(gate);
    drop(callback(
        state,
        i,
        if input { MM_MIM_OPEN } else { MM_MOM_OPEN },
        0,
        0,
    ));
    0
}
fn close(mut s: Lock, i: usize) -> u32 {
    let c = &mut s.slots[i];
    if c.refs != 0 || c.head != 0 {
        return MIDIERR_STILLPLAYING;
    }
    c.started = false;
    c.closing = true;
    let input = c.input;
    s = callback(s, i, if input { MM_MIM_CLOSE } else { MM_MOM_CLOSE }, 0, 0);
    s.slots[i] = Client::default();
    drop(s);
    let _gate = LIFETIME.lock().unwrap_or_else(|e| e.into_inner());
    let mut s = lock();
    if s.slots.iter().all(|c| c.id == 0) {
        let old = s.transport.take();
        drop(s);
        if let Some(t) = old {
            t.stop()
        }
    }
    0
}
fn send(mut s: Lock, i: usize, data: &[u8]) -> (Lock, u32) {
    let Some(t) = s.transport.clone() else {
        return (s, MMSYSERR_NODRIVER);
    };
    s.slots[i].refs += 1;
    let p = s.slots[i].port;
    drop(s);
    let ok = t.transmit(p, data);
    drop(t);
    let mut s = lock();
    s.slots[i].refs -= 1;
    (s, if ok { 0 } else { MMSYSERR_ERROR })
}
fn caps(input: bool, port: usize, a: usize, b: usize) -> u32 {
    if a == 0 {
        return MMSYSERR_INVALPARAM;
    }
    let mut name = [0u16; 32];
    for (dst, v) in name
        .iter_mut()
        .zip(format!("AMT8-{}:{}", if input { "in" } else { "out" }, port + 1).encode_utf16())
    {
        *dst = v
    }
    unsafe {
        if input {
            let data = MIDIINCAPSW {
                vDriverVersion: VERSION,
                szPname: name,
                ..Default::default()
            };
            ptr::copy_nonoverlapping(
                (&raw const data).cast::<u8>(),
                a as *mut u8,
                b.min(size_of::<MIDIINCAPSW>()),
            )
        } else {
            let data = MIDIOUTCAPSW {
                vDriverVersion: VERSION,
                szPname: name,
                wTechnology: MOD_MIDIPORT as u16,
                wChannelMask: 65535,
                ..Default::default()
            };
            ptr::copy_nonoverlapping(
                (&raw const data).cast::<u8>(),
                a as *mut u8,
                b.min(size_of::<MIDIOUTCAPSW>()),
            )
        }
    }
    0
}
fn message(input: bool, port: usize, msg: u32, user: usize, a: usize, b: usize) -> u32 {
    if matches!(msg, DRVM_INIT | DRVM_EXIT | DRVM_ENABLE | DRVM_DISABLE) {
        return 0;
    }
    if msg
        == if input {
            MIDM_GETNUMDEVS
        } else {
            MODM_GETNUMDEVS
        }
    {
        return 8;
    }
    if port >= 8 {
        return MMSYSERR_BADDEVICEID;
    }
    if msg
        == if input {
            MIDM_GETDEVCAPS
        } else {
            MODM_GETDEVCAPS
        }
    {
        return caps(input, port, a, b);
    }
    if msg == if input { MIDM_OPEN } else { MODM_OPEN } {
        return open(port, input, user, a, b as u32);
    }
    let mut s = lock();
    let Some(i) = s
        .slots
        .iter()
        .position(|c| user != 0 && c.id == user && c.port == port && c.input == input)
    else {
        return MMSYSERR_INVALHANDLE;
    };
    if s.slots[i].closing {
        return MIDIERR_STILLPLAYING;
    }
    let h = a as *mut MIDIHDR;
    match (input, msg) {
        (true, MIDM_CLOSE) | (false, MODM_CLOSE) => return close(s, i),
        (true, MIDM_PREPARE | MIDM_UNPREPARE | MIDM_ADDBUFFER)
        | (false, MODM_PREPARE | MODM_UNPREPARE | MODM_LONGDATA) => {
            let err = check(h, b);
            if err != 0 {
                return err;
            }
            unsafe {
                match msg {
                    MIDM_PREPARE | MODM_PREPARE => (*h).dwFlags |= MHDR_PREPARED,
                    MIDM_UNPREPARE | MODM_UNPREPARE => (*h).dwFlags &= !MHDR_PREPARED,
                    _ => {
                        if (*h).dwFlags & MHDR_PREPARED == 0 {
                            return MIDIERR_UNPREPARED;
                        }
                        (*h).dwFlags = ((*h).dwFlags & !MHDR_DONE) | MHDR_INQUEUE;
                        if input {
                            let c = &mut s.slots[i];
                            (*h).dwBytesRecorded = 0;
                            (*h).lpNext = ptr::null_mut();
                            if c.tail != 0 {
                                (*(c.tail as *mut MIDIHDR)).lpNext = h
                            } else {
                                c.head = a
                            }
                            c.tail = a;
                        } else {
                            let (s, r) = send(
                                s,
                                i,
                                std::slice::from_raw_parts(
                                    (*h).lpData,
                                    (*h).dwBufferLength as usize,
                                ),
                            );
                            done(h);
                            if r == 0 {
                                drop(callback(s, i, MM_MOM_DONE, a, 0))
                            }
                            return r;
                        }
                    }
                }
            }
        }
        (true, MIDM_START) => {
            if !s.slots[i].started {
                let Some((boundary, origin)) = s.transport.as_ref().and_then(|t| t.input_start())
                else {
                    return MMSYSERR_ERROR;
                };
                let c = &mut s.slots[i];
                c.boundary = Some(boundary);
                c.origin = origin;
                c.started = true
            }
        }
        (true, MIDM_STOP | MIDM_RESET) => reset(s, i, msg == MIDM_RESET),
        (false, MODM_DATA) => {
            let Some(n) = midi::length(a as u8) else {
                return MMSYSERR_INVALPARAM;
            };
            return send(s, i, &a.to_le_bytes()[..n]).1;
        }
        (false, MODM_RESET) => return send(s, i, &midi::reset_bytes()).1,
        _ => return MMSYSERR_NOTSUPPORTED,
    }
    0
}
// WinMM provides valid callback descriptors and buffers until returned.
// Do not unwind through an application or a Windows system entry point.
macro_rules! entry {
    ($name:ident,$input:expr) => {
        /// # Safety
        /// Supply valid WinMM message parameters, callbacks and writable header
        /// storage. Queued headers and data must remain live and exclusively
        /// available to the driver until returned to the client.
        #[unsafe(no_mangle)]
        pub unsafe extern "system" fn $name(
            port: u32,
            msg: u32,
            user: usize,
            a: usize,
            b: usize,
        ) -> u32 {
            std::panic::catch_unwind(|| message($input, port as usize, msg, user, a, b))
                .unwrap_or(MMSYSERR_ERROR)
        }
    };
}
entry!(midMessage, true);
entry!(modMessage, false);
/// # Safety
/// The handle and message arguments must satisfy the WinMM DriverProc
/// contract, including any pointers passed through to DefDriverProc.
#[unsafe(no_mangle)]
pub unsafe extern "system" fn DriverProc(
    id: usize,
    dev: HDRVR,
    msg: u32,
    a: isize,
    b: isize,
) -> isize {
    match msg {
        DRV_LOAD | DRV_ENABLE | DRV_OPEN | DRV_CLOSE | DRV_DISABLE | DRV_FREE => 1,
        DRV_INSTALL | DRV_REMOVE => DRVCNF_OK as isize,
        DRV_QUERYCONFIGURE => 0,
        _ => unsafe { DefDriverProc(id, dev, msg, a, b) },
    }
}

#[cfg(test)]
mod validation;
