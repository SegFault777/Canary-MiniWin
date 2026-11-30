// SPDX-License-Identifier: GPL-3.0-only
//! A fixed-size bitmap over `u32` words, for page-frame accounting and the like. No allocation: the storage is a const-generic array.

#[derive(Clone)]
pub struct Bitmap<const WORDS: usize> {
    words: [u32; WORDS],
}

impl<const WORDS: usize> Bitmap<WORDS> {
    pub const BITS: usize = WORDS * 32;

    pub const fn new() -> Self {
        Bitmap { words: [0; WORDS] }
    }
    pub fn set(&mut self, i: usize) {
        if i < Self::BITS {
            self.words[i / 32] |= 1 << (i % 32);
        }
    }
    pub fn clear(&mut self, i: usize) {
        if i < Self::BITS {
            self.words[i / 32] &= !(1 << (i % 32));
        }
    }
    pub fn get(&self, i: usize) -> bool {
        i < Self::BITS && self.words[i / 32] & (1 << (i % 32)) != 0
    }
    /// The first clear bit at or after `from`, or `None` when every bit from there on is set.
    pub fn first_clear(&self, from: usize) -> Option<usize> {
        let mut i = from;
        while i < Self::BITS {
            let w = self.words[i / 32] | ((1u32 << (i % 32)) - 1);        // bits below `i` count as set
            if w != u32::MAX {
                return Some(i / 32 * 32 + (!w).trailing_zeros() as usize);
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
            while len < n && start + len < Self::BITS && !self.get(start + len) {
                len += 1;
            }
            if len == n {
                return Some(start);
            }
            if start + len >= Self::BITS {
                return None;
            }
            start = self.first_clear(start + len + 1)?;
        }
    }
    pub fn count_set(&self) -> usize {
        self.words.iter().map(|w| w.count_ones() as usize).sum()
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
}
