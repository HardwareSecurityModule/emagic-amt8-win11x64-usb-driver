// SPDX-License-Identifier: Apache-2.0
//! Fixed-width, pointer-free shared memory. All bus fields are guarded by
//! one Windows mutex, including listener membership and owner changes.
use std::{
    mem::size_of,
    ptr::{null, null_mut},
};
use windows_sys::Win32::{
    Foundation::*,
    Security::{Authorization::*, *},
    System::{Memory::*, Threading::*},
};
pub const READERS: usize = 16;
pub const RING: usize = 65536;
#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Item {
    pub stamp: u32,
    pub port: u8,
    pub byte: u8,
    pub pad: [u8; 2],
}
#[repr(C)]
pub struct Bus {
    pub online: u32,
    pub written: u32,
    pub epoch: u32,
    pub request: u32,
    pub completed: u32,
    pub ok: u32,
    pub len: u32,
    pub bytes: [u8; 32],
    pub listeners: u32,
    pub last: [u32; 8],
    pub credit: [u32; 8],
    pub clock_at: [u32; 8],
    pub period: [u32; 8],
    pub rx: [Item; RING],
}
const _: () = {
    assert!(size_of::<Bus>() == 524480);
    assert!(std::mem::offset_of!(Bus, rx) == 192);
};
pub struct Handle(pub HANDLE);
// Owned kernel handles remain live for all users of the surrounding Arc.
unsafe impl Send for Handle {}
unsafe impl Sync for Handle {}
impl Drop for Handle {
    fn drop(&mut self) {
        unsafe {
            CloseHandle(self.0);
        }
    }
}
impl Handle {
    pub fn new(h: HANDLE) -> Option<Self> {
        if h.is_null() || h == INVALID_HANDLE_VALUE {
            None
        } else {
            Some(Self(h))
        }
    }
    pub fn event() -> Option<Self> {
        unsafe { Self::new(CreateEventW(null(), 1, 0, null())) }
    }
    pub fn set(&self) {
        unsafe {
            SetEvent(self.0);
        }
    }
    pub fn reset(&self) {
        unsafe {
            ResetEvent(self.0);
        }
    }
    pub fn wait(&self, ms: u32) -> u32 {
        unsafe { WaitForSingleObject(self.0, ms) }
    }
    pub fn acquire(&self, ms: u32) -> Option<Guard<'_>> {
        let r = self.wait(ms);
        if r == WAIT_OBJECT_0 || r == WAIT_ABANDONED {
            Some(Guard(self, r == WAIT_ABANDONED, std::marker::PhantomData))
        } else {
            None
        }
    }
}
pub struct Guard<'a>(&'a Handle, bool, std::marker::PhantomData<*mut ()>);
impl Drop for Guard<'_> {
    fn drop(&mut self) {
        unsafe {
            ReleaseMutex(self.0.0);
        }
    }
}
struct Local(*mut std::ffi::c_void);
impl Drop for Local {
    fn drop(&mut self) {
        unsafe {
            LocalFree(self.0);
        }
    }
}
pub fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain([0]).collect()
}
pub struct Shared {
    objects: Vec<Handle>,
    view: MEMORY_MAPPED_VIEW_ADDRESS,
    pub quit: Handle,
}
// Every view access is scoped to with_bus. Handles and view outlive both workers.
unsafe impl Send for Shared {}
unsafe impl Sync for Shared {}
impl Drop for Shared {
    fn drop(&mut self) {
        unsafe {
            UnmapViewOfFile(self.view);
        }
    }
}
pub const LEADER: usize = 2;
pub const WRITER: usize = 3;
pub const KICK: usize = 4;
pub const REPLY: usize = 5;
pub const PORT: usize = 6;
pub const WAKE: usize = 14;
pub const LEASE: usize = WAKE + READERS;
impl Shared {
    pub fn at(&self, i: usize) -> &Handle {
        &self.objects[i]
    }
    pub fn with_bus<R>(&self, f: impl FnOnce(&mut Bus) -> R) -> Option<R> {
        let guard = self.at(1).acquire(500)?;
        // Only one non-recursive critical section. Never call application code here.
        let b = unsafe { &mut *self.view.Value.cast::<Bus>() };
        if guard.1 {
            b.epoch = b.epoch.wrapping_add(1);
            b.len = 0;
            b.ok = 0;
            b.completed = b.request;
            self.at(REPLY).set();
        }
        Some(f(b))
    }
    pub fn create() -> Option<Self> {
        unsafe {
            let mut raw = null_mut();
            if OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mut raw) == 0 {
                return None;
            }
            let token = Handle::new(raw)?;
            let mut user = [0usize; 32];
            let mut stats = TOKEN_STATISTICS::default();
            let mut n = 0;
            if GetTokenInformation(
                token.0,
                TokenUser,
                user.as_mut_ptr().cast(),
                size_of_val(&user) as u32,
                &mut n,
            ) == 0
                || GetTokenInformation(
                    token.0,
                    TokenStatistics,
                    (&raw mut stats).cast(),
                    size_of::<TOKEN_STATISTICS>() as u32,
                    &mut n,
                ) == 0
            {
                return None;
            }
            let sid = (*user.as_ptr().cast::<TOKEN_USER>()).User.Sid;
            let mut text = null_mut();
            if ConvertSidToStringSidW(sid, &mut text) == 0 {
                return None;
            }
            let _text = Local(text.cast());
            let mut len = 0;
            while *text.add(len) != 0 {
                len += 1
            }
            let name = String::from_utf16(std::slice::from_raw_parts(text, len)).ok()?;
            let acl = wide(&format!("O:{name}D:P(A;;GA;;;{name})"));
            let mut sa = SECURITY_ATTRIBUTES {
                nLength: size_of::<SECURITY_ATTRIBUTES>() as u32,
                ..Default::default()
            };
            if ConvertStringSecurityDescriptorToSecurityDescriptorW(
                acl.as_ptr(),
                SDDL_REVISION_1,
                &mut sa.lpSecurityDescriptor,
                null_mut(),
            ) == 0
            {
                return None;
            }
            let _sd = Local(sa.lpSecurityDescriptor);
            let id = stats.AuthenticationId;
            let test_mode;
            let mode = if cfg!(test) {
                test_mode = format!("Test{}", std::process::id());
                &test_mode
            } else if cfg!(feature = "simulation") {
                "Sim"
            } else {
                "086A"
            };
            let prefix = format!(
                "Local\\AmtNative.{mode}.v2.{:08x}{:08x}.",
                id.HighPart, id.LowPart
            );
            let mut objects = Vec::with_capacity(LEASE + READERS);
            for i in 0..LEASE + READERS {
                let name = wide(&format!("{prefix}{i}"));
                let p = name.as_ptr();
                let h = Handle::new(match i {
                    0 => CreateFileMappingW(
                        INVALID_HANDLE_VALUE,
                        &sa,
                        PAGE_READWRITE,
                        0,
                        size_of::<Bus>() as u32,
                        p,
                    ),
                    KICK | REPLY => CreateEventW(&sa, 0, 0, p),
                    WAKE..LEASE => CreateEventW(&sa, 0, 0, p),
                    _ => CreateMutexW(&sa, 0, p),
                })?;
                let mut owner = null_mut();
                let mut desc = null_mut();
                if GetSecurityInfo(
                    h.0,
                    SE_KERNEL_OBJECT,
                    OWNER_SECURITY_INFORMATION,
                    &mut owner,
                    null_mut(),
                    null_mut(),
                    null_mut(),
                    &mut desc,
                ) != 0
                {
                    return None;
                }
                let _desc = Local(desc);
                if owner.is_null() || EqualSid(owner, sid) == 0 {
                    return None;
                }
                objects.push(h);
            }
            let quit = Handle::event()?;
            let view = MapViewOfFile(objects[0].0, FILE_MAP_ALL_ACCESS, 0, 0, size_of::<Bus>());
            if view.Value.is_null() {
                return None;
            }
            Some(Self {
                objects,
                view,
                quit,
            })
        }
    }
}
