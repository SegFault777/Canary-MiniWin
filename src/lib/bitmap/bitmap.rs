// SPDX-License-Identifier: GPL-3.0-only
//! A bitmap over `u32` words, for page-frame accounting and the like. No allocation: the words are either an array inside the value
//! (`Bitmap<WORDS>`, size known at compile time) or somebody else's memory (`Bits::view`, size known at run time -- the page-frame
//! bitmap of src/mm/pmm lives in RAM that only exists once the kernel has asked the BIOS how much there is). Bit `i` is bit `i % 32` of
//! word `i / 32`. Bits at or past `bits()` do not exist: `get` says false, `set` and `clear` ignore them, `first_clear` never returns one.
//! (A bitmap is only a row of lamps. The lamps do not care what they are lit for.)

pub struct Bits<T> {
    words: T,
    bits: usize,
}

/// A bitmap that owns its words, `WORDS * 32` bits.
pub type Bitmap<const WORDS: usize> = Bits<[u32; WORDS]>;

impl<const WORDS: usize> Bits<[u32; WORDS]> {
    pub const BITS: usize = WORDS * 32;

    pub const fn new() -> Self {
        Bits { words: [0; WORDS], bits: WORDS * 32 }
    }
}

impl<'a> Bits<&'a mut [u32]> {
    /// A bitmap of `bits` bits over `words` (`bits` is cut down to what the words can hold). The words are used as they are, not cleared.
    pub fn view(words: &'a mut [u32], bits: usize) -> Self {
        let cap = words.len() * 32;
        Bits { words, bits: if bits < cap { bits } else { cap } }
    }
}

impl<T: AsRef<[u32]>> Bits<T> {
    pub fn bits(&self) -> usize {
        self.bits
    }
    pub fn get(&self, i: usize) -> bool {
        i < self.bits && self.words.as_ref()[i / 32] & (1 << (i % 32)) != 0
    }
    /// The first clear bit at or after `from`, or `None` when every bit from there on is set.
    pub fn first_clear(&self, from: usize) -> Option<usize> {
        let words = self.words.as_ref();
        let mut i = from;
        while i < self.bits {
            let w = words[i / 32] | ((1u32 << (i % 32)) - 1);        // bits below `i` count as set
            if w != u32::MAX {
                let found = i / 32 * 32 + (!w).trailing_zeros() as usize;
                return if found < self.bits { Some(found) } else { None };     // (the last word may be only partly ours)
            }
            i = (i / 32 + 1) * 32;
        }
        None
    }
    /// A run of `n` clear bits at or after `from`; the index of its first bit. (First fit.)
    pub fn find_run(&self, from: usize, n: usize) -> Option<usize> {
        if n == 0 {
            return None;
        }
        let mut start = self.first_clear(from)?;
        loop {
            let mut len = 0;
            while len < n && start + len < self.bits && !self.get(start + len) {
                len += 1;
            }
            if len == n {
                return Some(start);
            }
            if start + len >= self.bits {
                return None;
            }
            start = self.first_clear(start + len + 1)?;
        }
    }
    pub fn count_set(&self) -> usize {
        let words = self.words.as_ref();
        let full = self.bits / 32;
        let mut n: usize = words[..full].iter().map(|w| w.count_ones() as usize).sum();
        let rest = self.bits % 32;
        if rest != 0 {
            n += (words[full] & ((1u32 << rest) - 1)).count_ones() as usize;
        }
        n
    }
    pub fn count_clear(&self) -> usize {
        self.bits - self.count_set()
    }
    /// The longest run of clear bits at or after `from` (0 when there is none).
    pub fn longest_clear_run(&self, from: usize) -> usize {
        let (mut best, mut at) = (0, from);
        while let Some(s) = self.first_clear(at) {
            let mut e = s;
            while e < self.bits && !self.get(e) {
                e += 1;
            }
            if e - s > best {
                best = e - s;
            }
            at = e;
        }
        best
    }
}

impl<T: AsRef<[u32]> + AsMut<[u32]>> Bits<T> {
    pub fn set(&mut self, i: usize) {
        if i < self.bits {
            self.words.as_mut()[i / 32] |= 1 << (i % 32);
        }
    }
    pub fn clear(&mut self, i: usize) {
        if i < self.bits {
            self.words.as_mut()[i / 32] &= !(1 << (i % 32));
        }
    }
    /// Sets (or clears) the bits `first .. first + n`.
    pub fn fill(&mut self, first: usize, n: usize, on: bool) {
        for i in first..first.saturating_add(n).min(self.bits) {
            if on {
                self.set(i);
            } else {
                self.clear(i);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn set_clear_get() {
        let mut b = Bitmap::<4>::new();
        assert!(!b.get(5));
        b.set(5);
        b.set(127);
        assert!(b.get(5) && b.get(127) && !b.get(6));
        b.clear(5);
        assert!(!b.get(5));
        b.set(1000);                                  // out of range: ignored
        assert!(!b.get(1000));
        assert_eq!(b.count_set(), 1);
    }

    #[test]
    fn first_clear_skips_full_words() {
        let mut b = Bitmap::<3>::new();
        for i in 0..40 {
            b.set(i);
        }
        assert_eq!(b.first_clear(0), Some(40));
        assert_eq!(b.first_clear(41), Some(41));
        for i in 40..96 {
            b.set(i);
        }
        assert_eq!(b.first_clear(0), None);
    }

    #[test]
    fn runs() {
        let mut b = Bitmap::<2>::new();
        b.set(0);
        b.set(3);
        b.set(10);
        assert_eq!(b.find_run(0, 2), Some(1));
        assert_eq!(b.find_run(0, 6), Some(4));
        assert_eq!(b.find_run(0, 53), Some(11));
        assert_eq!(b.find_run(0, 54), None);
        assert_eq!(b.find_run(0, 0), None);
    }

    #[test]
    fn a_view_stops_where_its_bits_stop() {
        let mut w = [0u32; 2];
        let mut b = Bits::view(&mut w, 40);          // 40 bits over 64: the last 24 lamps are not ours
        assert_eq!(b.bits(), 40);
        b.fill(0, 38, true);
        assert_eq!(b.first_clear(0), Some(38));
        b.set(38);
        b.set(39);
        assert_eq!(b.first_clear(0), None);          // bit 40 is clear in the word but is not a bit of this map
        assert_eq!(b.count_set(), 40);
        assert_eq!(b.count_clear(), 0);
        assert_eq!(b.find_run(0, 1), None);
        b.set(60);                                   // outside: ignored, and it must not be counted either
        assert_eq!(b.count_set(), 40);
        assert_eq!(Bits::view(&mut [0u32; 1], 99).bits(), 32);   // cut down to what the words hold
    }

    #[test]
    fn lamps_that_are_not_ours_are_left_alone() {
        let mut w = [u32::MAX; 2];                    // every lamp of both words is lit, but the map owns only the first 40
        let mut b = Bits::view(&mut w, 40);
        b.clear(50);                                  // not a bit of this map: must not put out somebody else's lamp
        b.clear(63);
        b.fill(30, 100, false);                       // clears 30 ..= 39 and stops
        drop(b);
        assert_eq!(w[0], 0x3FFF_FFFFu32);              // bits 0..=29 survive (30 and 31 were cleared)
        assert_eq!(w[1], u32::MAX << 8);              // bits 32..=39 cleared, 40.. untouched
    }

    #[test]
    fn view_counts_and_longest_run() {
        let mut w = [0u32; 3];
        let mut b = Bits::view(&mut w, 90);
        assert_eq!(b.longest_clear_run(0), 90);
        b.set(10);
        b.set(80);
        assert_eq!(b.longest_clear_run(0), 69);       // 11 ..= 79
        assert_eq!(b.longest_clear_run(81), 9);       // 81 ..= 89
        assert_eq!(b.longest_clear_run(90), 0);
        b.fill(11, 69, true);
        assert_eq!(b.longest_clear_run(0), 10);       // 0 ..= 9
        assert_eq!(b.count_set(), 71);
    }
}
