// SPDX-License-Identifier: Apache-2.0
#[cfg(not(feature = "simulation"))]
use crate::usb::Device;
use crate::{ipc::*, midi};
use std::{
    sync::{Arc, Mutex},
    thread::{self, JoinHandle},
};
use windows_sys::Win32::{
    Foundation::*,
    Media::{timeBeginPeriod, timeEndPeriod},
    System::{Performance::*, Threading::*},
};
#[cfg(feature = "simulation")]
struct Device(Handle);
#[cfg(feature = "simulation")]
impl Device {
    fn attach(_: &mut midi::Router) -> Option<Self> {
        Some(Self(Handle::event()?))
    }
    fn input(&self) -> HANDLE {
        self.0.0
    }
    fn read(&mut self) -> Option<([u8; 32], usize)> {
        None
    }
}
pub fn now() -> u32 {
    unsafe {
        let (mut t, mut f) = (0i64, 0i64);
        QueryPerformanceFrequency(&mut f);
        QueryPerformanceCounter(&mut t);
        if f <= 0 {
            return 0;
        }
        ((t / f) * 1000 + (t % f) * 1000 / f) as u32
    }
}
fn wait(handles: &[HANDLE], delay: u32) -> u32 {
    unsafe { WaitForMultipleObjects(handles.len() as u32, handles.as_ptr(), 0, delay) }
}
// Only driver-owned workers opt in. Never change a DAW's calling thread.
// A raw HANDLE keeps this guard !Send so it reverts on the registering thread.
struct AudioWorker(HANDLE);
impl AudioWorker {
    fn enter() -> Self {
        unsafe {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
            let mut index = 0;
            // A null handle leaves the original priority in force, e.g. MMCSS disabled.
            Self(AvSetMmThreadCharacteristicsW(
                windows_sys::w!("Audio"),
                &mut index,
            ))
        }
    }
}
impl Drop for AudioWorker {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe {
                AvRevertMmThreadCharacteristics(self.0);
            }
        }
    }
}
fn sleep(ms: u32) {
    unsafe { Sleep(ms) }
}
pub struct Transport {
    shared: Arc<Shared>,
    threads: Mutex<Vec<JoinHandle<()>>>,
    timer: bool,
}
impl Drop for Transport {
    fn drop(&mut self) {
        self.stop();
        if self.timer {
            unsafe {
                timeEndPeriod(1);
            }
        }
    }
}
impl Transport {
    pub fn start() -> Option<Arc<Self>> {
        let shared = Arc::new(Shared::create()?);
        let (cursor, epoch) = shared.with_bus(|b| (b.written, b.epoch))?;
        let t = Self {
            shared: shared.clone(),
            threads: Mutex::new(Vec::new()),
            timer: unsafe { timeBeginPeriod(1) == 0 },
        };
        {
            let mut workers = t.threads.lock().ok()?;
            let bus = shared.clone();
            workers.push(
                thread::Builder::new()
                    .name("AMT8 USB".into())
                    .spawn(move || owner(&bus))
                    .ok()?,
            );
            for _ in 0..220 {
                if shared.with_bus(|b| b.online != 0)? {
                    break;
                }
                sleep(10)
            }
            if !shared.with_bus(|b| b.online != 0)? {
                return None;
            }
            workers.push(
                thread::Builder::new()
                    .name("AMT8 MIDI".into())
                    .spawn(move || listen(&shared, cursor, epoch))
                    .ok()?,
            );
        }
        Some(Arc::new(t))
    }
    pub fn stop(&self) {
        self.shared.quit.set();
        for worker in self
            .threads
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .drain(..)
        {
            let _ = worker.join();
        }
    }
    pub fn input_start(&self) -> Option<(u32, u32)> {
        self.shared.with_bus(|b| (b.written, now()))
    }
    fn packet(&self, data: &[u8]) -> Option<()> {
        self.submit(data, 2000)
    }
    // WRITER serializes callers. A timeout cannot retract a USB transfer.
    // Refuse to overwrite it until completion or owner cancellation.
    fn submit(&self, data: &[u8], timeout: u32) -> Option<()> {
        let s = &self.shared;
        let seq = s.with_bus(|b| {
            if b.online == 0 || b.request != b.completed {
                return None;
            }
            b.bytes[..data.len()].copy_from_slice(data);
            b.len = data.len() as u32;
            b.request = b.request.wrapping_add(1);
            s.at(REPLY).reset();
            Some(b.request)
        })??;
        s.at(KICK).set();
        let start = now();
        loop {
            let remaining = timeout.saturating_sub(now().wrapping_sub(start));
            if remaining == 0 || wait(&[s.quit.0, s.at(REPLY).0], remaining) != 1 {
                return None;
            }
            let (completed, ok) = s.with_bus(|b| (b.completed, b.ok))?;
            if completed == seq {
                return (ok != 0).then_some(());
            }
        }
    }
    pub fn transmit(&self, port: usize, data: &[u8]) -> bool {
        self.send(port, data).is_some()
    }
    fn send(&self, p: usize, data: &[u8]) -> Option<()> {
        if p >= 8 || data.is_empty() || data.iter().any(|b| matches!(b, 0xf5 | 0xff)) {
            return None;
        }
        let s = &self.shared;
        let output = s.at(WRITER);
        // A real-time byte may interrupt a SysEx stream between USB packets.
        if data.len() == 1 && data[0] >= 248 {
            let _writer = output.acquire(2000)?;
            if data[0] == 248 {
                s.with_bus(|b| {
                    let n = now();
                    b.period[p] = midi::predict(b.period[p], n.wrapping_sub(b.clock_at[p]));
                    b.clock_at[p] = n;
                })?;
            }
            return self.packet(&[245, p as u8 + 1, data[0], 255]);
        }
        let _port = s.at(PORT + p).acquire(30000)?;
        let bulk = data.len() > 3;
        for payload in data.chunks(6) {
            let mut packet = [255; 9];
            packet[0] = 245;
            packet[1] = p as u8 + 1;
            packet[2..2 + payload.len()].copy_from_slice(payload);
            let mut ready = false;
            for _ in 0..32 {
                ready = s.with_bus(|b| {
                    let n = now();
                    let (credit, ok) = midi::reserve(
                        b.credit[p],
                        n.wrapping_sub(b.last[p]),
                        b.period[p],
                        n.wrapping_sub(b.clock_at[p]),
                        payload.len() as u32,
                        bulk,
                    );
                    b.last[p] = n;
                    b.credit[p] = credit;
                    ok
                })?;
                if ready {
                    break;
                }
                sleep(1)
            }
            if !ready {
                return None;
            }
            let _writer = if bulk {
                output.acquire(0).or_else(|| {
                    sleep(1);
                    output.acquire(2000)
                })?
            } else {
                output.acquire(2000)?
            };
            self.packet(&packet[..payload.len() + 3])?;
        }
        Some(())
    }
}
fn ingest(s: &Shared, r: &mut midi::Router, bytes: &[u8]) -> Option<()> {
    let stamp = now();
    let mask = s.with_bus(|b| {
        let before = b.written;
        r.feed(bytes, |port, byte| {
            b.rx[b.written as usize % RING] = Item {
                stamp,
                port,
                byte,
                pad: [0; 2],
            };
            b.written = b.written.wrapping_add(1);
        });
        if b.written != before { b.listeners } else { 0 }
    })?;
    for i in 0..READERS {
        if mask & (1 << i) != 0 {
            s.at(WAKE + i).set()
        }
    }
    Some(())
}
fn serve(s: &Shared, mut dev: Device, mut route: midi::Router) -> Option<()> {
    s.with_bus(|b| {
        b.epoch = b.epoch.wrapping_add(1);
        b.online = 1;
    })?;
    loop {
        let input = dev.input();
        match wait(&[s.quit.0, s.at(KICK).0, input], INFINITE) {
            1 => {
                let (packet, n, seq, completed) =
                    s.with_bus(|b| (b.bytes, b.len as usize, b.request, b.completed))?;
                if seq == completed || n == 0 || n > 32 {
                    continue;
                }
                #[cfg(feature = "simulation")]
                let ok = ingest(s, &mut route, &packet[..n]).is_some();
                #[cfg(not(feature = "simulation"))]
                let ok = dev.write(&packet[..n]);
                s.with_bus(|b| {
                    b.completed = seq;
                    b.ok = ok as u32;
                })?;
                s.at(REPLY).set();
                if !ok {
                    return None;
                }
                if unsafe { WaitForSingleObject(input, 0) } != WAIT_OBJECT_0 {
                    continue;
                }
            }
            2 => (),
            _ => return None,
        }
        let (buf, n) = dev.read()?;
        ingest(s, &mut route, &buf[..n])?;
    }
}
fn offline(s: &Shared) -> Option<()> {
    s.with_bus(|b| {
        b.online = 0;
        if b.completed != b.request {
            b.completed = b.request;
            b.ok = 0;
            b.len = 0;
            s.at(REPLY).set();
        }
    })
}
fn owner(s: &Shared) {
    let _audio = AudioWorker::enter();
    loop {
        let result = wait(&[s.quit.0, s.at(LEADER).0], INFINITE);
        if result != 1 && result != WAIT_ABANDONED + 1 {
            break;
        }
        let mut route = midi::Router::new();
        if offline(s).is_some()
            && let Some(dev) = Device::attach(&mut route)
        {
            serve(s, dev, route);
        }
        offline(s);
        unsafe {
            ReleaseMutex(s.at(LEADER).0);
        }
        if s.quit.wait(500) != WAIT_TIMEOUT {
            break;
        }
    }
}
fn listen(s: &Shared, mut cursor: u32, mut epoch: u32) {
    let _audio = AudioWorker::enter();
    let lease = (0..READERS).find_map(|i| s.at(LEASE + i).acquire(0).map(|g| (i, g)));
    let mut events = [s.quit.0, std::ptr::null_mut()];
    let (count, timeout) = if let Some((i, _)) = &lease {
        events[1] = s.at(WAKE + i).0;
        s.with_bus(|b| b.listeners |= 1 << i);
        (2, 250)
    } else {
        (1, 1)
    };
    let mut delay = 0;
    let mut batch = [Item::default(); 512];
    loop {
        if matches!(wait(&events[..count], delay), WAIT_OBJECT_0 | WAIT_FAILED) {
            break;
        }
        let Some((lost, n)) = s.with_bus(|b| {
            let available = b.written.wrapping_sub(cursor) as usize;
            let lost = available > RING || epoch != b.epoch;
            epoch = b.epoch;
            let n = if available > RING {
                cursor = b.written;
                0
            } else {
                available.min(batch.len())
            };
            for item in &mut batch[..n] {
                *item = b.rx[cursor as usize % RING];
                cursor = cursor.wrapping_add(1);
            }
            delay = if available > n { 0 } else { timeout };
            (lost, n)
        }) else {
            continue;
        };
        if lost {
            crate::discontinuity()
        }
        let first = cursor.wrapping_sub(n as u32);
        for (i, x) in batch[..n].iter().enumerate() {
            if x.port < 8 {
                crate::receive(x.port, x.byte, x.stamp, first.wrapping_add(i as u32))
            }
        }
    }
    if let Some((i, _)) = &lease {
        s.with_bus(|b| b.listeners &= !(1 << i));
    }
}

#[cfg(test)]
#[test]
fn delayed_reply_and_handover() {
    let s = Arc::new(Shared::create().unwrap());
    let t = Transport {
        shared: s.clone(),
        threads: Mutex::new(Vec::new()),
        timer: false,
    };
    s.with_bus(|b| {
        b.online = 1;
        b.request = u32::MAX;
        b.completed = b.request;
    })
    .unwrap();
    assert!(t.submit(&[1], 5).is_none());
    assert_eq!(s.at(KICK).wait(0), WAIT_OBJECT_0);
    assert!(t.submit(&[2], 5).is_none());
    s.with_bus(|b| {
        assert_eq!((b.request, b.bytes[0]), (0, 1));
        b.completed = b.request;
        b.ok = 1;
    })
    .unwrap();
    thread::scope(|scope| {
        scope.spawn(|| {
            assert_eq!(s.at(KICK).wait(2000), WAIT_OBJECT_0);
            s.at(REPLY).set(); // previous completion signalled late
            sleep(20);
            s.with_bus(|b| {
                assert_eq!(b.request, 1);
                b.completed = b.request;
                b.ok = 1;
            })
            .unwrap();
            s.at(REPLY).set();
            assert_eq!(s.at(KICK).wait(2000), WAIT_OBJECT_0);
            offline(&s).unwrap();
        });
        assert!(t.packet(&[3]).is_some());
        assert!(t.packet(&[4]).is_none());
    });
    s.with_bus(|b| {
        assert_eq!(
            (b.online, b.completed, b.request, b.len, b.ok),
            (0, 2, 2, 0, 0)
        )
    })
    .unwrap();
}
