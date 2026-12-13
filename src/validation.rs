// SPDX-License-Identifier: Apache-2.0
//! Keep this oracle independent of midi::length and Parser::step.
//! Port of the 1.1.1 C short path. SysEx/realtime have their own integration tests.
use super::midi::{Event, Parser};
use std::mem::{align_of, offset_of, size_of};
use windows_sys::Win32::Media::Audio::MIDIHDR;
#[derive(Default)]
struct Oracle {
    status: u8,
    want: u8,
    used: u8,
    first: u32,
    packed: u32,
}
impl Oracle {
    fn push(&mut self, b: u8, t: u32) -> Event {
        if b >= 128 {
            *self = Self::default();
            if b == 246 {
                return Event::Short(246, t);
            }
            self.want = if b < 240 {
                if b & 224 == 192 { 1 } else { 2 }
            } else if b == 241 || b == 243 {
                1
            } else if b == 242 {
                2
            } else {
                return Event::None;
            };
            self.status = b;
            self.first = t;
            self.packed = b as u32;
        } else if self.status != 0 {
            if self.used == 0 && self.packed == 0 {
                self.first = t;
                self.packed = self.status as u32
            }
            self.used += 1;
            self.packed |= (b as u32) << (8 * self.used);
            if self.used == self.want {
                let msg = self.packed;
                self.used = 0;
                self.packed = 0;
                if self.status >= 240 {
                    self.status = 0
                }
                return Event::Short(msg, self.first);
            }
        }
        Event::None
    }
}
#[test]
fn differential_2m() {
    let mut p = Parser::default();
    let mut reference = Oracle::default();
    let mut seed = 0x414d5438u32;
    let (mut n, mut messages) = (0, 0);
    for i in 0..2_000_000u32 {
        seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
        let b = if i >= 65536 {
            (seed >> 24) as u8
        } else if i & 1 != 0 {
            (i >> 8) as u8
        } else {
            (i >> 1) as u8
        };
        if b == 240 || b >= 248 {
            continue;
        }
        let t = 0xffff0000u32.wrapping_add(i);
        let event = p.step(b, t);
        assert_eq!(event, reference.push(b, t), "byte {i}");
        n += 1;
        if event != Event::None {
            messages += 1
        }
    }
    assert_eq!((n, messages), (1_929_701, 505_411));
}
#[test]
fn packed_legacy_header() {
    assert_eq!(align_of::<MIDIHDR>(), 1);
    let dims = (
        size_of::<MIDIHDR>(),
        offset_of!(MIDIHDR, lpNext),
        offset_of!(MIDIHDR, dwOffset),
    );
    assert_eq!(
        dims,
        if cfg!(target_pointer_width = "64") {
            (112, 28, 44)
        } else {
            (64, 20, 28)
        }
    );
}
#[test]
fn every_realtime_interleaving() {
    for rt in 248..=254 {
        for pos in 0..=5 {
            let mut p = Parser::default();
            let mut got = Vec::new();
            for (i, b) in [144, 12, 0, 0, 127, 246].into_iter().enumerate() {
                if i == pos {
                    assert_eq!(p.step(rt, 99), Event::Short(rt as u32, 99))
                }
                if let e @ Event::Short(_, _) = p.step(b, i as u32) {
                    got.push(e)
                }
            }
            assert_eq!(
                got,
                [
                    Event::Short(0xc90, 0),
                    Event::Short(0x7f0090, 3),
                    Event::Short(246, 5)
                ]
            );
        }
    }
}
#[test]
fn fragmented_sysex() {
    for size in [2usize, 3, 6, 7, 32, 4095, 4096, 4097, 65536] {
        let mut parser = Parser::default();
        for i in 0..size {
            let b = if i == 0 {
                240
            } else if i == size - 1 {
                247
            } else {
                (i & 127) as u8
            };
            if i % 3 == 1 {
                assert_eq!(parser.step(248, 2), Event::Short(248, 2))
            }
            assert_eq!(parser.step(b, 3), Event::Long(b, i == size - 1));
        }
        assert_eq!(parser.step(0, 4), Event::None)
    }
}

#[test]
fn start_filters_backlog_but_accepts_long_sessions() {
    let mut c = super::Client {
        origin: 50,
        boundary: Some(0),
        ..Default::default()
    };
    assert_eq!(super::input_time(&mut c, u32::MAX, 50), None);
    for (i, t) in [0u32, 0x7fffffff, 0x80000000, u32::MAX, 0, 1]
        .into_iter()
        .enumerate()
    {
        assert_eq!(
            super::input_time(&mut c, i as u32, t.wrapping_add(50)),
            Some(t)
        );
    }
    c.boundary = Some(9);
    c.origin = u32::MAX;
    assert_eq!(super::input_time(&mut c, 8, u32::MAX), None);
    assert_eq!(super::input_time(&mut c, 9, 0), Some(1));
}
