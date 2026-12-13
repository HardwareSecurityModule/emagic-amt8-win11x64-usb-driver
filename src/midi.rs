// SPDX-License-Identifier: Apache-2.0
//! Allocation-free MIDI state machines. No foreign pointers or handles.
#![forbid(unsafe_code)]
pub fn length(s: u8) -> Option<usize> {
    Some(match s {
        0x80..=0xbf | 0xe0..=0xef | 0xf2 => 3,
        0xc0..=0xdf | 0xf1 | 0xf3 => 2,
        0xf6 | 0xf8..=0xfe => 1,
        _ => return None,
    })
}
#[derive(Clone, Copy, Default)]
pub struct Parser {
    status: u8,
    first: u32,
    data: Option<u8>,
    running: bool,
    sysex: bool,
    dropping: bool,
}
#[derive(Debug, PartialEq)]
pub enum Event {
    None,
    Short(u32, u32),
    Long(u8, bool),
    Interrupted,
}
impl Parser {
    pub fn discard(&mut self) {
        self.dropping = true
    }
    pub fn step(&mut self, b: u8, t: u32) -> Event {
        if b >= 0xf8 {
            return Event::Short(b.into(), t);
        }
        if self.sysex && b >= 0x80 && b != 0xf7 {
            *self = Self::default();
            return Event::Interrupted;
        }
        if b == 0xf0 {
            *self = Self {
                sysex: true,
                ..Self::default()
            }
        }
        if self.sysex {
            self.sysex = b != 0xf7;
            return if self.dropping {
                Event::None
            } else {
                Event::Long(b, !self.sysex)
            };
        }
        if b >= 0x80 {
            *self = Self::default();
            match length(b) {
                Some(1) => return Event::Short(b.into(), t),
                Some(_) => {
                    self.first = t;
                    self.status = b
                }
                _ => (),
            }
            return Event::None;
        }
        let Some(n) = length(self.status) else {
            return Event::None;
        };
        if self.running {
            self.first = t;
            self.running = false
        }
        let msg = if let Some(prev) = self.data.take() {
            (b as u32) << 16 | (prev as u32) << 8
        } else if n == 3 {
            self.data = Some(b);
            return Event::None;
        } else {
            (b as u32) << 8
        };
        let s = self.status;
        if s >= 0xf0 {
            self.status = 0
        } else {
            self.running = true
        }
        Event::Short(msg | s as u32, self.first)
    }
}
#[derive(Default)]
pub struct Router {
    port: u8,
    select: bool,
}
impl Router {
    pub fn new() -> Self {
        Self {
            port: 1,
            select: false,
        }
    }
    pub fn feed(&mut self, bytes: &[u8], mut deliver: impl FnMut(u8, u8)) {
        for &b in bytes {
            if b == 255 {
                break;
            }
            if self.select {
                self.port = if b <= 8 { b } else { 0 };
                self.select = false
            } else if b == 0xf5 {
                self.select = true
            } else if self.port != 0 {
                deliver(self.port - 1, b)
            }
        }
    }
}
pub fn reserve(
    credit: u32,
    elapsed: u32,
    period: u32,
    age: u32,
    bytes: u32,
    bulk: bool,
) -> (u32, bool) {
    let (cap, rate) = if bulk { (10000, 2450) } else { (18000, 3000) };
    let budget = (credit.min(cap) + elapsed.min(100) * rate).min(cap);
    let protect = bulk && (10..=125).contains(&period) && age <= period && period - age <= 4;
    let cost = bytes.saturating_mul(1000);
    if !protect && budget >= cost {
        (budget - cost, true)
    } else {
        (budget, false)
    }
}
pub fn predict(prior: u32, gap: u32) -> u32 {
    match gap {
        0..=9 => prior,
        10..=125 if (10..=125).contains(&prior) => (prior * 3 + gap + 2) / 4,
        10..=125 => gap,
        _ => 0,
    }
}
pub fn reset_bytes() -> [u8; 96] {
    let mut bytes = [0; 96];
    for (i, c) in bytes.as_chunks_mut::<6>().0.iter_mut().enumerate() {
        let s = 0xb0 + i as u8;
        c.copy_from_slice(&[s, 64, 0, s, 123, 0])
    }
    bytes
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn channel_matrix() {
        for s in 0x80u8..=0xef {
            let mut p = Parser::default();
            assert_eq!(p.step(s, 0), Event::None);
            for v in 0..128u8 {
                let n = if (0xc0..=0xdf).contains(&s) { 2 } else { 3 };
                let mut m = s as u32 | (v as u32) << 8;
                let mut e = p.step(v, v as u32);
                assert_eq!(p.step(248, 31), Event::Short(248, 31));
                if n == 3 {
                    assert_eq!(e, Event::None);
                    m |= ((127 - v) as u32) << 16;
                    e = p.step(127 - v, 300)
                }
                assert_eq!(e, Event::Short(m, v as u32));
            }
        }
    }
    #[test]
    fn system_common() {
        for (s, n) in [(241, 1), (242, 2), (243, 1)] {
            let mut p = Parser::default();
            p.step(s, u32::MAX);
            if n == 2 {
                p.step(0, 0);
            }
            assert_eq!(p.step(0, 1), Event::Short(s as u32, u32::MAX));
            assert_eq!(p.step(1, 2), Event::None)
        }
    }
    #[test]
    fn framing() {
        let mut r = Router::new();
        let mut got = Vec::new();
        for b in [
            &[245, 255][..],
            &[8, 1, 245, 9, 3, 245, 0, 2, 245, 1, 248, 255, 3],
        ] {
            r.feed(b, |p, b| got.push((p, b)))
        }
        assert_eq!(got, [(7, 1), (0, 248)]);
    }
    #[test]
    fn pacing() {
        assert_eq!(reserve(0, 10, 21, 17, 6, true), (10000, false));
        assert_eq!(reserve(0, 10, 21, 16, 6, true), (4000, true));
        assert_eq!(reserve(u32::MAX, u32::MAX, 0, 0, 3, false), (15000, true));
        assert_eq!(predict(21, 125), 47);
        assert_eq!(predict(21, 126), 0)
    }
    #[test]
    fn sysex_resync() {
        let mut p = Parser::default();
        assert_eq!(p.step(240, 0), Event::Long(240, false));
        p.discard();
        assert_eq!(p.step(248, 1), Event::Short(248, 1));
        assert_eq!(p.step(1, 2), Event::None);
        assert_eq!(p.step(240, 3), Event::Interrupted);
        assert_eq!(p.step(240, 3), Event::Long(240, false));
        assert_eq!(p.step(247, 4), Event::Long(247, true));
    }
}
