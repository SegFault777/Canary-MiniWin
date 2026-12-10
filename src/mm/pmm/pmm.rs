// SPDX-License-Identifier: GPL-3.0-only
//! The physical page-frame manager (1.1-alpha-15-n): which 4 KB frames of the managed range are taken, and by whom.
//!
//! Two tables live in the first frames of the range they describe, so the manager costs no `.bss`: a bitmap (1 bit per frame, set = taken)
//! and an owner map (1 byte per frame). The frames that hold the tables are marked taken and are never handed out. An OWNER is a small
//! number: 0 is the kernel, 1.. are the program windows. Nobody can give back frames that belong to somebody else -- that is refused, and
//! counted -- and the number of frames each owner holds is always at hand (`ps`, `mem`), which is the groundwork for a memory limit per
//! program. This file knows nothing about addresses: a frame is an index, and src/mm/heap/mm.c turns indexes into pointers.
use crate::bitmap::Bits;

/// Owners 0 .. OWNERS-1 exist (the kernel and the program windows; ui/window.h has PW_MAX = 4).
pub const OWNERS: usize = 8;

/// How the two tables are laid out for `nframes` frames, and how many frames they take.
#[derive(Debug, PartialEq, Eq, Clone, Copy)]
pub struct Layout {
    pub map_words: usize,
    pub owner_off: usize,                 // byte offset of the owner map (right behind the bitmap)
    pub reserved: usize,                  // frames the tables occupy, from frame 0
}

pub const FRAME: usize = 4096;

pub const fn layout(nframes: usize) -> Layout {
    let map_words = (nframes + 31) / 32;
    let bytes = map_words * 4 + nframes;
    Layout { map_words, owner_off: map_words * 4, reserved: (bytes + FRAME - 1) / FRAME }
}

#[derive(Debug, PartialEq, Eq, Clone, Copy)]
pub enum Free {
    Ok,
    Bad,                                   // outside the range, inside the tables, or not all taken
    Foreign,                               // taken, but not (all) by that owner
}

pub struct Pmm<'a> {
    map: Bits<&'a mut [u32]>,
    owner: &'a mut [u8],
    nframes: usize,
    reserved: usize,
    free: usize,
    hint: usize,                           // where the next search starts: just behind the last allocation
    held: [u32; OWNERS],                   // frames per owner (the table frames are nobody's)
    pub foreign_frees: u32,
}

impl<'a> Pmm<'a> {
    /// Takes over `map` (at least `layout(nframes).map_words` words) and `owner` (`nframes` bytes): clears them and marks the table frames taken.
    /// `None` when the range is too small to be worth it or the slices are too short.
    pub fn new(map: &'a mut [u32], owner: &'a mut [u8], nframes: usize) -> Option<Self> {
        let l = layout(nframes);
        if nframes < 8 || map.len() < l.map_words || owner.len() < nframes || l.reserved >= nframes {
            return None;
        }
        map.iter_mut().for_each(|w| *w = 0);
        owner.iter_mut().for_each(|b| *b = 0);
        let mut m = Bits::view(map, nframes);
        m.fill(0, l.reserved, true);
        Some(Pmm { map: m, owner, nframes, reserved: l.reserved, free: nframes - l.reserved, hint: l.reserved, held: [0; OWNERS], foreign_frees: 0 })
    }

    /// `n` contiguous frames for `owner`: the index of the first (first fit, starting just behind the previous allocation and wrapping once),
    /// or `None` (nothing that long, or an owner that does not exist).
    pub fn alloc(&mut self, n: usize, owner: u32) -> Option<usize> {
        if owner as usize >= OWNERS || n == 0 || n > self.free {
            return None;
        }
        let first = self.map.find_run(self.hint, n).or_else(|| self.map.find_run(self.reserved, n))?;
        self.map.fill(first, n, true);
        self.owner[first..first + n].iter_mut().for_each(|b| *b = owner as u8);
        self.free -= n;
        self.held[owner as usize] += n as u32;
        self.hint = if first + n < self.nframes { first + n } else { self.reserved };
        Some(first)
    }

    /// Gives `n` frames from `first` back. All or nothing: every one of them must be taken, and taken by `owner`.
    pub fn release(&mut self, first: usize, n: usize, owner: u32) -> Free {
        if owner as usize >= OWNERS || n == 0 || first < self.reserved || first > self.nframes || n > self.nframes - first {
            return Free::Bad;
        }
        if (first..first + n).any(|f| !self.map.get(f)) {
            return Free::Bad;
        }
        if self.owner[first..first + n].iter().any(|&b| b as u32 != owner) {
            self.foreign_frees += 1;
            return Free::Foreign;
        }
        self.map.fill(first, n, false);
        self.owner[first..first + n].iter_mut().for_each(|b| *b = 0);
        self.free += n;
        self.held[owner as usize] -= n as u32;
        if first < self.hint {
            self.hint = first;
        }
        Free::Ok
    }

    pub fn total(&self) -> usize {
        self.nframes - self.reserved
    }
    pub fn reserved(&self) -> usize {
        self.reserved
    }
    pub fn free(&self) -> usize {
        self.free
    }
    pub fn held(&self, owner: u32) -> u32 {
        self.held.get(owner as usize).copied().unwrap_or(0)
    }
    pub fn is_taken(&self, frame: usize) -> bool {
        self.map.get(frame)
    }
    pub fn owner_of(&self, frame: usize) -> Option<u32> {
        if frame >= self.reserved && self.map.get(frame) { Some(self.owner[frame] as u32) } else { None }
    }
    /// The longest run of free frames: the biggest `alloc` that can succeed right now.
    pub fn largest_run(&self) -> usize {
        self.map.longest_clear_run(self.reserved)
    }

    /// Recounts everything from the tables themselves and compares it with the running numbers. Returns the number of disagreements (0 = healthy).
    pub fn check(&self) -> u32 {
        let mut bad = 0;
        if self.map.count_clear() != self.free {
            bad += 1;                                                 // the free counter and the bitmap disagree
        }
        if (0..self.reserved).any(|f| !self.map.get(f)) {
            bad += 1;                                                 // a table frame was given away
        }
        let mut per = [0u32; OWNERS];
        for f in self.reserved..self.nframes {
            let o = self.owner[f] as usize;
            if self.map.get(f) {
                if o >= OWNERS {
                    bad += 1;
                } else {
                    per[o] += 1;
                }
            } else if o != 0 {
                bad += 1;                                             // a free frame with an owner
            }
        }
        if per != self.held {
            bad += 1;                                                 // the per-owner counts and the owner map disagree
        }
        bad
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tables(nframes: usize) -> (Vec<u32>, Vec<u8>) {
        let l = layout(nframes);
        (vec![0xDEAD_BEEF; l.map_words], vec![0xEE; nframes])         // junk: new() must clear it
    }

    #[test]
    fn layout_numbers() {
        assert_eq!(layout(2048), Layout { map_words: 64, owner_off: 256, reserved: 1 });      // 2304 bytes
        assert_eq!(layout(1800), Layout { map_words: 57, owner_off: 228, reserved: 1 });
        assert_eq!(layout(31_000).reserved, 9);                       // 121 MB: 3.9 KB of bitmap + 31 KB of owners = 34,876 bytes
        assert_eq!(layout(262_144).reserved, 72);                     // 1 GB: 32 KB + 256 KB = 294,912 bytes, exactly 72 frames
        assert_eq!(layout(4096 * 4 / 5).owner_off % 4, 0);
    }

    #[test]
    fn starts_clean_and_refuses_small_or_short() {
        let (mut m, mut o) = tables(2048);
        let p = Pmm::new(&mut m, &mut o, 2048).unwrap();
        assert_eq!((p.total(), p.free(), p.reserved(), p.largest_run(), p.check()), (2047, 2047, 1, 2047, 0));
        assert!(p.is_taken(0) && !p.is_taken(1));
        let (mut m, mut o) = tables(4);
        assert!(Pmm::new(&mut m, &mut o, 4).is_none());               // too small
        let (mut m, mut o) = tables(2048);
        assert!(Pmm::new(&mut m[..10], &mut o, 2048).is_none());      // bitmap too short
        assert!(Pmm::new(&mut m, &mut o[..2047], 2048).is_none());    // owner map too short
    }

    #[test]
    fn first_fit_with_a_rolling_hint() {
        let (mut m, mut o) = tables(2048);
        let mut p = Pmm::new(&mut m, &mut o, 2048).unwrap();
        let a = p.alloc(3, 0).unwrap();
        let b = p.alloc(1, 0).unwrap();
        assert_eq!((a, b), (1, 4));
        assert_eq!(p.release(a, 3, 0), Free::Ok);                     // freeing below the hint moves the hint down: the hole is found again
        assert_eq!(p.alloc(2, 0), Some(1));
        assert_eq!(p.alloc(1, 0), Some(3));                           // the rest of the old hole
        assert_eq!(p.alloc(1, 0), Some(5));                           // 4 is taken: the search goes on from behind the last allocation
        assert_eq!(p.check(), 0);
    }

    #[test]
    fn the_search_wraps_to_holes_below_the_hint() {
        let (mut m, mut o) = tables(64);
        let mut p = Pmm::new(&mut m, &mut o, 64).unwrap();
        let a = p.alloc(2, 0).unwrap();                               // 1, 2
        assert_eq!((p.alloc(3, 0), a), (Some(3), 1));                 // 3 .. 5
        assert_eq!(p.release(a, 2, 0), Free::Ok);                     // a hole of 2 at 1, below everything
        assert_eq!(p.alloc(3, 0), Some(6));                           // too big for the hole: 6 .. 8, the hint is now 9
        assert_eq!(p.alloc(54, 0), Some(9));                          // 9 .. 62: one frame (63) is left at the end
        assert_eq!(p.alloc(2, 0), Some(1));                           // nothing of 2 behind the hint: wrap round to the hole
        assert_eq!(p.alloc(1, 0), Some(63));
        assert_eq!((p.free(), p.alloc(1, 0), p.check()), (0, None, 0));
        assert_eq!(p.release(60, 4, 0), Free::Ok);                    // the very last frames can be given back and taken again
        assert_eq!(p.alloc(4, 0), Some(60));
    }

    #[test]
    fn the_end_of_the_range_is_not_exceeded() {
        let (mut m, mut o) = tables(40);                              // 40 frames: the bitmap word has 24 unused bits
        let mut p = Pmm::new(&mut m, &mut o, 40).unwrap();
        assert_eq!(p.alloc(40, 0), None);                             // one is the table
        assert_eq!(p.alloc(39, 0), Some(1));
        assert_eq!(p.alloc(1, 0), None);
        assert_eq!(p.release(39, 2, 0), Free::Bad);                   // 39, 40: 40 is not a frame
        assert_eq!(p.release(40, 1, 0), Free::Bad);
        assert_eq!(p.release(41, 0, 0), Free::Bad);
        assert_eq!(p.release(usize::MAX, 2, 0), Free::Bad);           // no overflow
        assert_eq!(p.release(1, usize::MAX, 0), Free::Bad);
        assert_eq!(p.check(), 0);
    }

    #[test]
    fn bad_frees_change_nothing() {
        let (mut m, mut o) = tables(2048);
        let mut p = Pmm::new(&mut m, &mut o, 2048).unwrap();
        let a = p.alloc(3, 0).unwrap();
        assert_eq!(p.release(a, 3, 0), Free::Ok);
        assert_eq!(p.release(a, 3, 0), Free::Bad);                    // double free
        let a = p.alloc(3, 0).unwrap();
        assert_eq!(p.release(a, 4, 0), Free::Bad);                    // one frame too many: the fourth is free -- nothing is released
        assert_eq!(p.release(a + 1, 3, 0), Free::Bad);
        assert_eq!(p.release(0, 1, 0), Free::Bad);                    // the table itself
        assert_eq!(p.free(), 2044);
        assert!(p.is_taken(a) && p.is_taken(a + 1) && p.is_taken(a + 2));
        assert_eq!(p.release(a, 3, 99), Free::Bad);                   // an owner that does not exist
        assert_eq!(p.alloc(1, 99), None);
        assert_eq!(p.alloc(0, 0), None);
        assert_eq!(p.alloc(2048, 0), None);
        assert_eq!(p.check(), 0);
    }

    #[test]
    fn owners_are_counted_and_cannot_free_each_other() {
        let (mut m, mut o) = tables(2048);
        let mut p = Pmm::new(&mut m, &mut o, 2048).unwrap();
        let k = p.alloc(2, 0).unwrap();
        let a = p.alloc(5, 1).unwrap();
        let b = p.alloc(7, 2).unwrap();
        assert_eq!((p.held(0), p.held(1), p.held(2), p.held(3), p.held(500)), (2, 5, 7, 0, 0));
        assert_eq!((p.owner_of(k), p.owner_of(a + 4), p.owner_of(b), p.owner_of(a + 5 + 7), p.owner_of(0)), (Some(0), Some(1), Some(2), None, None));
        assert_eq!(p.release(a, 5, 2), Free::Foreign);                // program 2 does not own program 1's frames
        assert_eq!(p.release(a, 5, 0), Free::Foreign);                // not even the kernel (by this call)
        assert_eq!(p.release(b - 1, 2, 2), Free::Foreign);            // half its own, half somebody else's: nothing is released
        assert_eq!((p.foreign_frees, p.held(1), p.held(2), p.free()), (3, 5, 7, 2047 - 14));
        assert!(p.is_taken(b - 1) && p.is_taken(b));
        assert_eq!(p.release(a, 5, 1), Free::Ok);
        assert_eq!((p.held(1), p.owner_of(a)), (0, None));
        assert_eq!(p.release(b, 7, 2), Free::Ok);
        assert_eq!((p.held(2), p.free(), p.check()), (0, 2047 - 2, 0));
    }

    #[test]
    fn largest_run_follows_the_holes() {
        let (mut m, mut o) = tables(2048);
        let mut p = Pmm::new(&mut m, &mut o, 2048).unwrap();
        let mid = p.alloc(1, 0).unwrap();                             // frame 1
        let blk = p.alloc(100, 0).unwrap();
        let end = p.alloc(1, 0).unwrap();
        assert_eq!((mid, blk, end), (1, 2, 102));
        assert_eq!(p.largest_run(), 2048 - 103);
        p.release(blk, 100, 0);
        assert_eq!(p.largest_run(), 2048 - 103);                      // the tail is still the biggest
        let big = p.alloc(2048 - 103, 0).unwrap();
        assert_eq!(p.largest_run(), 100);                             // the hole is all that is left
        assert_eq!(p.alloc(101, 0), None);
        assert_eq!(p.alloc(100, 0), Some(blk));
        let _ = big;
        assert_eq!((p.largest_run(), p.free()), (0, 0));
    }

    #[test]
    fn check_notices_damage() {
        let (mut m, mut o) = tables(2048);
        {
            let mut p = Pmm::new(&mut m, &mut o, 2048).unwrap();
            p.alloc(3, 1).unwrap();
            assert_eq!(p.check(), 0);
            p.free += 1;                                              // a counter that lies
            assert_eq!(p.check(), 1);
            p.free -= 1;
            p.held[1] += 1;
            assert_eq!(p.check(), 1);                                 // a per-owner count that lies
            p.held[1] -= 1;
            p.map.clear(0);                                           // a table frame freed behind its back
            assert!(p.check() >= 1);
            p.map.set(0);
            p.owner[500] = 3;                                         // a free frame that has an owner
            assert_eq!(p.check(), 1);
            p.owner[500] = 0;
            assert_eq!(p.check(), 0);
        }
        o[1] = 9;                                                     // an owner that does not exist
        let p = Pmm { map: Bits::view(&mut m, 2048), owner: &mut o, nframes: 2048, reserved: 1, free: 2044, hint: 1, held: [0, 3, 0, 0, 0, 0, 0, 0], foreign_frees: 0 };
        assert!(p.check() >= 1);
    }

    #[test]
    fn a_long_random_run_keeps_every_number_honest() {
        let (mut m, mut o) = tables(1024);
        let mut p = Pmm::new(&mut m, &mut o, 1024).unwrap();
        let mut live: Vec<(usize, usize, u32)> = Vec::new();
        let mut x: u32 = 12345;
        for step in 0..20_000 {
            x = x.wrapping_mul(1664525).wrapping_add(1013904223);
            if x >> 28 < 7 || live.is_empty() {
                let n = 1 + (x >> 8) as usize % 9;
                let owner = (x >> 16) % OWNERS as u32;
                if let Some(f) = p.alloc(n, owner) {
                    assert!(live.iter().all(|&(a, l, _)| f + n <= a || a + l <= f), "overlap at step {}", step);
                    live.push((f, n, owner));
                }
            } else {
                let (f, n, owner) = live.swap_remove((x >> 8) as usize % live.len());
                assert_eq!(p.release(f, n, owner), Free::Ok);
            }
            if step % 997 == 0 {
                assert_eq!(p.check(), 0, "step {}", step);
            }
        }
        let taken: usize = live.iter().map(|l| l.1).sum();
        assert_eq!(p.free(), p.total() - taken);
        for (f, n, owner) in live {
            assert_eq!(p.release(f, n, owner), Free::Ok);
        }
        assert_eq!((p.free(), p.largest_run(), p.check()), (p.total(), p.total(), 0));
    }
}
