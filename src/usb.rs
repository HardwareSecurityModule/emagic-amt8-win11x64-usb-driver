// SPDX-License-Identifier: Apache-2.0
//! WinUSB ownership stays on the elected device thread.
use crate::{
    ipc::{Handle, wide},
    midi::Router,
};
use std::{
    cell::{Cell, UnsafeCell},
    mem::size_of,
    ptr::{null, null_mut},
    time::{Duration, Instant},
};
use windows_sys::{
    Win32::{
        Devices::{DeviceAndDriverInstallation::*, Usb::*},
        Foundation::*,
        Storage::FileSystem::*,
        System::{
            Com::CLSIDFromString,
            IO::{CancelIoEx, OVERLAPPED},
            Registry::*,
        },
    },
    core::GUID,
};
struct List(HDEVINFO);
impl Drop for List {
    fn drop(&mut self) {
        unsafe {
            SetupDiDestroyDeviceInfoList(self.0);
        }
    }
}
struct Key(HKEY);
impl Drop for Key {
    fn drop(&mut self) {
        unsafe {
            RegCloseKey(self.0);
        }
    }
}
fn interface(id: &[u16], guid: &GUID) -> Option<Vec<u16>> {
    unsafe {
        let set = SetupDiGetClassDevsW(
            guid,
            id.as_ptr(),
            null_mut(),
            DIGCF_PRESENT | DIGCF_DEVICEINTERFACE,
        );
        if set == -1 {
            return None;
        }
        let set = List(set);
        let mut data = SP_DEVICE_INTERFACE_DATA {
            cbSize: size_of::<SP_DEVICE_INTERFACE_DATA>() as u32,
            ..Default::default()
        };
        if SetupDiEnumDeviceInterfaces(set.0, null(), guid, 0, &mut data) == 0 {
            return None;
        }
        let mut words = [0u32; 1026];
        words[0] = size_of::<SP_DEVICE_INTERFACE_DETAIL_DATA_W>() as u32;
        if SetupDiGetDeviceInterfaceDetailW(
            set.0,
            &data,
            words.as_mut_ptr().cast(),
            size_of_val(&words) as u32,
            null_mut(),
            null_mut(),
        ) == 0
        {
            return None;
        }
        let path = std::slice::from_raw_parts(words.as_ptr().add(1).cast::<u16>(), 2048);
        let end = path.iter().position(|&n| n == 0)?;
        if end == 0 {
            return None;
        }
        Some(path[..=end].to_vec())
    }
}
fn resolve(set: HDEVINFO, dev: &SP_DEVINFO_DATA, id: &[u16]) -> Option<Vec<u16>> {
    unsafe {
        let key = SetupDiOpenDevRegKey(set, dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
        if key != INVALID_HANDLE_VALUE {
            let key = Key(key);
            for name in ["DeviceInterfaceGUIDs", "DeviceInterfaceGUID"] {
                let mut buf = [0u16; 1024];
                let mut size = 2044;
                if RegGetValueW(
                    key.0,
                    null(),
                    wide(name).as_ptr(),
                    RRF_RT_REG_MULTI_SZ | RRF_RT_REG_SZ,
                    null_mut(),
                    buf.as_mut_ptr().cast(),
                    &mut size,
                ) != 0
                {
                    continue;
                }
                for value in buf.split(|&u| u == 0).take_while(|v| !v.is_empty()) {
                    if value.len() != 38 || value[0] != 123 {
                        continue;
                    }
                    let mut guid = GUID::default();
                    if CLSIDFromString(value.as_ptr(), &mut guid) == 0
                        && let Some(path) = interface(id, &guid)
                    {
                        return Some(path);
                    }
                }
            }
        }
        interface(id, &GUID::from_u128(0xc0a15e1e_5fe3_4e6b_9d4d_872a63d4f6c2))
    }
}
pub fn discover() -> Option<Vec<u16>> {
    unsafe {
        let list = SetupDiGetClassDevsW(
            null(),
            wide("USB").as_ptr(),
            null_mut(),
            DIGCF_PRESENT | DIGCF_ALLCLASSES,
        );
        if list == -1 {
            return None;
        }
        let list = List(list);
        let mut found = None;
        for i in 0.. {
            let mut dev = SP_DEVINFO_DATA {
                cbSize: size_of::<SP_DEVINFO_DATA>() as u32,
                ..Default::default()
            };
            if SetupDiEnumDeviceInfo(list.0, i, &mut dev) == 0 {
                return if GetLastError() == ERROR_NO_MORE_ITEMS {
                    found
                } else {
                    None
                };
            }
            let mut id = [0u16; 512];
            if SetupDiGetDeviceInstanceIdW(list.0, &dev, id.as_mut_ptr(), 512, null_mut()) == 0 {
                return None;
            }
            let s = String::from_utf16_lossy(&id).to_ascii_uppercase();
            if !s.starts_with("USB\\VID_086A&PID_0001\\")
                && !s.starts_with("USB\\VID_086A&PID_0002\\")
            {
                continue;
            }
            if found.is_some() {
                return None;
            }
            let mut service = [0u16; 128];
            if SetupDiGetDeviceRegistryPropertyW(
                list.0,
                &dev,
                SPDRP_SERVICE,
                null_mut(),
                service.as_mut_ptr().cast(),
                254,
                null_mut(),
            ) == 0
                || !String::from_utf16_lossy(&service[..7]).eq_ignore_ascii_case("WinUSB\0")
            {
                return None;
            }
            found = Some(resolve(list.0, &dev, &id)?);
        }
        None
    }
}
// Each request owns stable heap storage until completion, including cancellation.
// Only Windows may access the packet and OVERLAPPED while pending.
struct Read {
    event: Handle,
    op: UnsafeCell<OVERLAPPED>,
    packet: UnsafeCell<[u8; 32]>,
    pending: Cell<bool>,
}
impl Read {
    fn submit(&self, io: WINUSB_INTERFACE_HANDLE) -> bool {
        unsafe {
            self.event.reset();
            *self.op.get() = OVERLAPPED {
                hEvent: self.event.0,
                ..Default::default()
            };
            let pending = WinUsb_ReadPipe(
                io,
                0x81,
                self.packet.get().cast(),
                32,
                null_mut(),
                self.op.get(),
            ) != 0
                || GetLastError() == ERROR_IO_PENDING;
            self.pending.set(pending);
            pending
        }
    }
}
pub struct Device {
    file: Handle,
    root: WINUSB_INTERFACE_HANDLE,
    io: WINUSB_INTERFACE_HANDLE,
    // WinUSB retains pointers to pending reads even when the vector moves.
    #[allow(clippy::vec_box)]
    reads: Vec<Box<Read>>,
    next: usize,
    ready: bool,
}
impl Device {
    pub fn input(&self) -> HANDLE {
        self.reads[self.next].event.0
    }
    pub fn write(&self, b: &[u8]) -> bool {
        unsafe {
            let mut n = 0;
            WinUsb_WritePipe(self.io, 2, b.as_ptr(), b.len() as u32, &mut n, null()) != 0
                && n as usize == b.len()
        }
    }
    pub fn read(&mut self) -> Option<([u8; 32], usize)> {
        unsafe {
            let slot = &self.reads[self.next];
            let mut n = 0;
            let ok = WinUsb_GetOverlappedResult(self.io, slot.op.get(), &mut n, 1);
            slot.pending.set(false);
            if ok == 0 || n > 32 {
                return None;
            }
            let packet = *slot.packet.get();
            if !slot.submit(self.io) {
                return None;
            }
            self.next = (self.next + 1) % 4;
            Some((packet, n as usize))
        }
    }
    fn drain(&mut self, ms: u64, r: &mut Router) -> Option<()> {
        let until = Instant::now() + Duration::from_millis(ms);
        while let Some(left) = until.checked_duration_since(Instant::now()) {
            match self.reads[self.next].event.wait(left.as_millis() as u32) {
                WAIT_TIMEOUT => break,
                WAIT_OBJECT_0 => {
                    let (buf, n) = self.read()?;
                    r.feed(&buf[..n], |_, _| {})
                }
                _ => return None,
            }
        }
        Some(())
    }
    pub fn attach(r: &mut Router) -> Option<Self> {
        unsafe {
            let path = discover()?;
            let file = Handle::new(CreateFileW(
                path.as_ptr(),
                GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE,
                null(),
                OPEN_EXISTING,
                FILE_FLAG_OVERLAPPED,
                null_mut(),
            ))?;
            let mut d = Self {
                file,
                root: null_mut(),
                io: null_mut(),
                reads: Vec::with_capacity(4),
                next: 0,
                ready: false,
            };
            if WinUsb_Initialize(d.file.0, &mut d.root) == 0
                || WinUsb_GetAssociatedInterface(d.root, 1, &mut d.io) == 0
            {
                return None;
            }
            let mut alt = 0;
            let timeout = 750u32;
            if WinUsb_GetCurrentAlternateSetting(d.io, &mut alt) == 0
                || (alt != 0 && WinUsb_SetCurrentAlternateSetting(d.io, 0) == 0)
                || WinUsb_SetPipePolicy(
                    d.io,
                    2,
                    PIPE_TRANSFER_TIMEOUT,
                    4,
                    (&raw const timeout).cast(),
                ) == 0
            {
                return None;
            }
            for _ in 0..4 {
                d.reads.push(Box::new(Read {
                    event: Handle::event()?,
                    op: UnsafeCell::new(OVERLAPPED::default()),
                    packet: UnsafeCell::new([0; 32]),
                    pending: Cell::new(false),
                }));
                if !d.reads.last()?.submit(d.io) {
                    return None;
                }
            }
            d.drain(200, r)?;
            for wait in [80, 80, 220] {
                if !d.write(&[240, 0, 32, 49, 100, 11, 0, 0, 247, 255]) {
                    return None;
                }
                d.drain(wait, r)?;
            }
            d.ready = true;
            Some(d)
        }
    }
}
impl Drop for Device {
    fn drop(&mut self) {
        unsafe {
            if self.ready {
                self.write(&[240, 0, 32, 49, 100, 16, 0, 127, 64, 247, 255]);
            }
            for s in &self.reads {
                if s.pending.get() {
                    CancelIoEx(self.file.0, s.op.get());
                }
            }
            for s in &self.reads {
                if s.pending.get() {
                    let mut n = 0;
                    WinUsb_GetOverlappedResult(self.io, s.op.get(), &mut n, 1);
                }
            }
            if !self.io.is_null() {
                WinUsb_Free(self.io);
            }
            if !self.root.is_null() {
                WinUsb_Free(self.root);
            }
        }
    }
}
