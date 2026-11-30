// SPDX-License-Identifier: GPL-3.0-only
//! The scheduler (1.1-alpha-15): a task table, priorities, round robin inside a priority, sleeping and waking, and a small feedback rule.
//! `no_std`, no `alloc`: a fixed table of `MAX_TASKS` tasks. Pure logic -- it knows nothing about stacks or the CPU; the C side
//! (src/kernel/sched/sched.h) owns the contexts and the timer interrupt and asks this code which task runs next.
//!
//! WHAT THE POLICY IS
//!  * `PRIO_LEVELS` priority levels, 0 = the most important. The task that is Ready at the best *effective* level runs; among tasks of the
//!    same level they take turns (round robin, the turn passes on after each dispatch).
//!  * A task gets a *quantum* of timer ticks per dispatch. When the timer says the quantum is used up (`tick` returns true) the C side
//!    preempts it -- if it can (a ring 3 program can; kernel code cannot be interrupted, it yields at its own call points).
//!  * Feedback: a task that uses its whole quantum `DEMOTE_AFTER` dispatches in a row is a CPU hog and drops one level (never below
//!    `PRIO_LEVELS-1`); a task that gives the CPU back early (it yielded, slept or blocked before the quantum was spent) climbs back one
//!    level at a time towards its base priority. A busy loop therefore cannot starve the desktop, and a program that mostly waits stays quick.
//!  * Aging: a Ready task that has not run for `AGING_TICKS` ticks is treated as one level better until it runs, so nothing waits for ever.
//!  * Sleeping tasks wake when the tick counter reaches their time (wrap-around safe); Blocked tasks wake when somebody calls `wake_obj`.

pub const MAX_TASKS: usize = 32;
pub const PRIO_LEVELS: usize = 4;
pub const DEMOTE_AFTER: u8 = 3;
pub const AGING_TICKS: u32 = 400;
/// A task at level `l` is looked at only every `FRAME_DIV[l]`-th frame (the desktop's frame counter): a hog that was demoted gets a small share, not just a short quantum.
pub const FRAME_DIV: [u32; PRIO_LEVELS] = [1, 1, 2, 4];

#[repr(u8)]
#[derive(Copy, Clone, PartialEq, Eq, Debug)]
pub enum State {
    Free = 0,
    Ready = 1,
    Running = 2,
    Sleeping = 3,
    Blocked = 4,
}

#[derive(Copy, Clone)]
pub struct Task {
    pub state: State,
    pub base_prio: u8,
    pub prio: u8,          // the level it is at now (feedback moves it)
    pub quantum: u32,
    pub slice_left: u32,
    pub wake_at: u32,      // Sleeping: the tick it wakes at
    pub wait_obj: u32,     // Blocked: what it waits for
    pub full_slices: u8,   // dispatches in a row that used the whole quantum
    pub waited: u32,       // ticks spent Ready since it last ran
    pub cpu_ticks: u64,
    pub runs: u32,
    pub tag: u32,          // the owner's own number (the C side keeps the program window's index here)
}

const FREE_TASK: Task = Task {
    state: State::Free, base_prio: 0, prio: 0, quantum: 0, slice_left: 0, wake_at: 0, wait_obj: 0,
    full_slices: 0, waited: 0, cpu_ticks: 0, runs: 0, tag: 0,
};

pub struct Sched {
    tasks: [Task; MAX_TASKS],
    current: i32,
    last: [i32; PRIO_LEVELS],   // the task most recently dispatched at each level (the round robin starts after it)
    pub ticks: u32,
}

impl Sched {
    pub const fn new() -> Self {
        Sched { tasks: [FREE_TASK; MAX_TASKS], current: -1, last: [-1; PRIO_LEVELS], ticks: 0 }
    }

    pub fn task(&self, id: i32) -> Option<&Task> {
        if id >= 0 && (id as usize) < MAX_TASKS && self.tasks[id as usize].state != State::Free { Some(&self.tasks[id as usize]) } else { None }
    }
    fn task_mut(&mut self, id: i32) -> Option<&mut Task> {
        if id >= 0 && (id as usize) < MAX_TASKS && self.tasks[id as usize].state != State::Free { Some(&mut self.tasks[id as usize]) } else { None }
    }
    pub fn current(&self) -> i32 {
        self.current
    }
    pub fn count(&self) -> usize {
        self.tasks.iter().filter(|t| t.state != State::Free).count()
    }

    /// A new Ready task. `prio` is clamped to the levels, a `quantum` of 0 means 1 tick. None when the table is full.
    pub fn create(&mut self, prio: u8, quantum: u32, tag: u32) -> Option<i32> {
        let p = (prio as usize).min(PRIO_LEVELS - 1) as u8;
        let slot = self.tasks.iter().position(|t| t.state == State::Free)?;
        self.tasks[slot] = Task { state: State::Ready, base_prio: p, prio: p, quantum: quantum.max(1), tag, ..FREE_TASK };
        self.tasks[slot].state = State::Ready;
        Some(slot as i32)
    }

    /// The task is gone. (Free is also what an unused slot is.)
    pub fn exit(&mut self, id: i32) {
        if let Some(t) = self.task_mut(id) {
            *t = FREE_TASK;
        }
        if self.current == id {
            self.current = -1;
        }
        for l in self.last.iter_mut() {
            if *l == id {
                *l = -1;
            }
        }
    }

    fn effective(&self, t: &Task) -> u8 {
        if t.waited >= AGING_TICKS && t.prio > 0 { t.prio - 1 } else { t.prio }
    }

    /// The task to run next, or None if nothing is Ready. It becomes Running with a fresh quantum.
    pub fn pick(&mut self) -> Option<i32> {
        self.pick_mask(0, 0)
    }

    /// Like `pick`, but skips the tasks whose bit is set in `exclude` (the ones that already had their turn in this frame of the desktop's main loop)
    /// and the ones whose level is not due in frame number `frame` (see `FRAME_DIV`).
    pub fn pick_mask(&mut self, exclude: u32, frame: u32) -> Option<i32> {
        let eligible = |s: &Sched, i: usize| -> bool {
            let t = &s.tasks[i];
            t.state == State::Ready && exclude & (1u32 << i) == 0 && frame % FRAME_DIV[s.effective(t) as usize] == 0
        };
        let mut best_level = u8::MAX;
        for i in 0..MAX_TASKS {
            if eligible(self, i) {
                best_level = best_level.min(self.effective(&self.tasks[i]));
            }
        }
        if best_level == u8::MAX {
            return None;
        }
        let start = (self.last[best_level as usize] + 1).rem_euclid(MAX_TASKS as i32) as usize;
        for k in 0..MAX_TASKS {
            let i = (start + k) % MAX_TASKS;
            if eligible(self, i) && self.effective(&self.tasks[i]) == best_level {
                let t = &mut self.tasks[i];
                t.state = State::Running;
                t.slice_left = t.quantum;
                t.waited = 0;
                t.runs = t.runs.wrapping_add(1);
                self.last[best_level as usize] = i as i32;
                self.current = i as i32;
                return Some(i as i32);
            }
        }
        None
    }

    /// One timer tick. Charges the running task, ages the Ready ones, wakes the sleepers whose time has come.
    /// Returns true when the running task has used up its quantum (the C side should preempt it if it can).
    pub fn tick(&mut self) -> bool {
        self.ticks = self.ticks.wrapping_add(1);
        let now = self.ticks;
        let mut expired = false;
        for (i, t) in self.tasks.iter_mut().enumerate() {
            match t.state {
                State::Running => {
                    t.cpu_ticks += 1;
                    t.slice_left = t.slice_left.saturating_sub(1);
                    if t.slice_left == 0 && i as i32 == self.current {
                        expired = true;
                    }
                }
                State::Ready => t.waited = t.waited.saturating_add(1),
                State::Sleeping => {
                    if (now.wrapping_sub(t.wake_at) as i32) >= 0 {
                        t.state = State::Ready;
                    }
                }
                _ => {}
            }
        }
        expired
    }

    /// The running task stops running: it used its quantum (`used_all`) or gave the CPU back early. This is where the feedback happens.
    fn off_cpu(&mut self, id: i32, to: State) {
        let used_all = match self.task(id) { Some(t) => t.slice_left == 0, None => return };
        if let Some(t) = self.task_mut(id) {
            if t.state != State::Running {
                return;
            }
            if used_all {
                t.full_slices = t.full_slices.saturating_add(1);
                if t.full_slices >= DEMOTE_AFTER && (t.prio as usize) < PRIO_LEVELS - 1 {
                    t.prio += 1;
                    t.full_slices = 0;
                }
            } else {
                t.full_slices = 0;
                if t.prio > t.base_prio {
                    t.prio -= 1;
                }
            }
            t.state = to;
        }
        if self.current == id {
            self.current = -1;
        }
    }

    /// The running task yields (or was preempted): back to Ready.
    pub fn yield_task(&mut self, id: i32) {
        self.off_cpu(id, State::Ready);
    }
    /// The running task sleeps for `ticks` ticks.
    pub fn sleep(&mut self, id: i32, ticks: u32) {
        let now = self.ticks;
        self.off_cpu(id, State::Sleeping);
        if let Some(t) = self.task_mut(id) {
            if t.state == State::Sleeping {
                t.wake_at = now.wrapping_add(ticks.max(1));
            }
        }
    }
    /// The running task waits for `obj` (non-zero) until `wake_obj(obj)`.
    pub fn block(&mut self, id: i32, obj: u32) {
        self.off_cpu(id, State::Blocked);
        if let Some(t) = self.task_mut(id) {
            if t.state == State::Blocked {
                t.wait_obj = obj;
            }
        }
    }
    /// Wake one sleeping or blocked task now.
    pub fn wake(&mut self, id: i32) -> bool {
        match self.task_mut(id) {
            Some(t) if t.state == State::Sleeping || t.state == State::Blocked => {
                t.state = State::Ready;
                t.wait_obj = 0;
                true
            }
            _ => false,
        }
    }
    /// Wake everything blocked on `obj`; how many.
    pub fn wake_obj(&mut self, obj: u32) -> u32 {
        let mut n = 0;
        for t in self.tasks.iter_mut() {
            if t.state == State::Blocked && t.wait_obj == obj && obj != 0 {
                t.state = State::Ready;
                t.wait_obj = 0;
                n += 1;
            }
        }
        n
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn run_ticks(s: &mut Sched, n: u32) -> bool {
        let mut e = false;
        for _ in 0..n {
            e |= s.tick();
        }
        e
    }

    #[test]
    fn best_priority_first_then_round_robin() {
        let mut s = Sched::new();
        let a = s.create(1, 5, 0).unwrap();
        let b = s.create(1, 5, 0).unwrap();
        let hi = s.create(0, 5, 0).unwrap();
        assert_eq!(s.pick(), Some(hi));
        s.yield_task(hi);
        assert_eq!(s.pick(), Some(hi));              // the higher level wins every time ...
        s.yield_task(hi);
        s.sleep(hi, 10);                             // ... until it has nothing to do
        // (yield_task above ended the dispatch; sleep on a non-running task does nothing)
        assert_eq!(s.pick(), Some(hi));
        s.sleep(hi, 1000);
        assert_eq!(s.pick(), Some(a));
        s.yield_task(a);
        assert_eq!(s.pick(), Some(b));               // same level: they take turns
        s.yield_task(b);
        assert_eq!(s.pick(), Some(a));
    }

    #[test]
    fn quantum_expires_and_hog_is_demoted() {
        let mut s = Sched::new();
        let hog = s.create(1, 4, 7).unwrap();
        let nice = s.create(1, 4, 8).unwrap();
        // the hog uses the whole quantum, three dispatches in a row
        for round in 0..3 {
            assert_eq!(s.pick(), Some(hog), "round {round}");
            assert!(run_ticks(&mut s, 4));
            s.yield_task(hog);
            assert_eq!(s.pick(), Some(nice));
            s.yield_task(nice);                      // `nice` gives the CPU back at once
        }
        assert_eq!(s.task(hog).unwrap().prio, 2);    // demoted a level
        assert_eq!(s.task(nice).unwrap().prio, 1);   // untouched
        assert_eq!(s.pick(), Some(nice));            // so `nice` now wins
        s.yield_task(nice);
        assert_eq!(s.pick(), Some(nice));
    }

    #[test]
    fn early_yield_climbs_back() {
        let mut s = Sched::new();
        let t = s.create(0, 4, 0).unwrap();
        s.tasks[t as usize].prio = 2;                // as if it had been demoted twice
        s.pick();
        s.tick();                                    // one tick of four: gave the CPU back early
        s.yield_task(t);
        assert_eq!(s.task(t).unwrap().prio, 1);
        s.pick();
        s.yield_task(t);
        assert_eq!(s.task(t).unwrap().prio, 0);
        s.pick();
        s.yield_task(t);
        assert_eq!(s.task(t).unwrap().prio, 0);      // never above the base
    }

    #[test]
    fn sleeping_wakes_on_time_even_across_wraparound() {
        let mut s = Sched::new();
        s.ticks = u32::MAX - 2;
        let t = s.create(1, 4, 0).unwrap();
        s.pick();
        s.sleep(t, 5);
        assert_eq!(s.task(t).unwrap().state, State::Sleeping);
        assert_eq!(s.pick(), None);
        run_ticks(&mut s, 4);
        assert_eq!(s.task(t).unwrap().state, State::Sleeping);
        run_ticks(&mut s, 1);
        assert_eq!(s.task(t).unwrap().state, State::Ready);
        assert_eq!(s.pick(), Some(t));
    }

    #[test]
    fn block_and_wake_obj() {
        let mut s = Sched::new();
        let a = s.create(1, 4, 0).unwrap();
        let b = s.create(1, 4, 0).unwrap();
        s.pick();
        s.block(a, 77);
        s.pick();
        s.block(b, 77);
        assert_eq!(s.pick(), None);
        assert_eq!(s.wake_obj(0), 0);                // 0 is "nothing", never a wait object
        assert_eq!(s.wake_obj(77), 2);
        assert!(s.pick().is_some());
        assert!(!s.wake(a) || s.task(a).unwrap().state == State::Ready);
    }

    #[test]
    fn aging_lets_a_starved_task_run() {
        let mut s = Sched::new();
        let hi = s.create(0, 4, 0).unwrap();
        let lo = s.create(1, 4, 0).unwrap();
        let mut lo_ran = false;
        for _ in 0..(AGING_TICKS + 10) {
            s.tick();
            if s.pick().map(|i| i == lo).unwrap_or(false) {
                lo_ran = true;
                break;
            }
            s.yield_task(hi);
        }
        assert!(lo_ran, "the lower level never got the CPU");
    }

    #[test]
    fn pick_mask_gives_everybody_one_turn_per_frame() {
        let mut s = Sched::new();
        let hi = s.create(0, 4, 0).unwrap();
        let lo = s.create(1, 4, 0).unwrap();
        let mut ran = 0u32;
        let mut order = [-1i32; 4];
        for n in 0..4 {
            match s.pick_mask(ran, 0) {
                Some(i) => { order[n] = i; ran |= 1 << i; s.yield_task(i); }
                None => break,
            }
        }
        assert_eq!(order[..2], [hi, lo]);            // the better level first, then the other, then nothing left this frame
        assert_eq!(order[2], -1);
    }

    #[test]
    fn low_levels_are_due_only_every_few_frames() {
        let mut s = Sched::new();
        let t = s.create(3, 4, 0).unwrap();          // FRAME_DIV[3] = 4
        assert_eq!(s.pick_mask(0, 1), None);
        assert_eq!(s.pick_mask(0, 2), None);
        assert_eq!(s.pick_mask(0, 3), None);
        assert_eq!(s.pick_mask(0, 4), Some(t));
    }

    #[test]
    fn table_full_and_exit() {
        let mut s = Sched::new();
        for _ in 0..MAX_TASKS {
            assert!(s.create(1, 1, 0).is_some());
        }
        assert!(s.create(1, 1, 0).is_none());
        s.exit(5);
        assert_eq!(s.count(), MAX_TASKS - 1);
        assert_eq!(s.create(9, 0, 3), Some(5));      // prio clamped, quantum 0 -> 1
        let t = s.task(5).unwrap();
        assert_eq!((t.prio as usize, t.quantum), (PRIO_LEVELS - 1, 1));
    }
}
