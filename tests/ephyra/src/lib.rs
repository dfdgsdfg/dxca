pub mod replay;

use std::collections::HashMap;

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct DxcaEphyraRunResult {
    pub ok: u32,
    pub violation_code: u32,
    pub fail_step: u32,
    pub steps_executed: u32,
    pub doorbell_wakes: u32,
    pub packets_sent: u32,
    pub peak_pending_slabs: u32,
    pub completed_epoch: u32,
    pub cursor_wraps: u32,
    pub safe_lock_commits: u32,
    pub rejected_overlap_locks: u32,
    pub play_cursor_bytes: u32,
}

pub const VIOL_OK: u32 = 0;
pub const VIOL_RING_BOUNDS: u32 = 1;
pub const VIOL_LOST_WAKEUP: u32 = 2;
pub const VIOL_USE_AFTER_FREE: u32 = 3;
pub const VIOL_CURSOR_OVERLAP: u32 = 4;

#[link(name = "dxca_ephyra_protocol")]
extern "C" {
    pub fn dxca_ephyra_ring_run_trace(
        capacity: u32,
        allow_unsafe_sleep: u8,
        actions: *const u8,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;

    pub fn dxca_ephyra_epoch_run_trace(
        max_epoch: u32,
        allow_unsafe_early_reclaim: u8,
        block_reclaim: u8,
        actions: *const u8,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;

    pub fn dxca_ephyra_cursor_run_trace(
        buffer_bytes: u32,
        lead_bytes: u32,
        allow_unsafe_overlap: u8,
        actions: *const u8,
        args: *const u32,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;
}

pub struct SplitMix64 {
    state: u64,
}

impl SplitMix64 {
    pub fn new(seed: u64) -> Self {
        Self { state: seed }
    }

    pub fn next_u64(&mut self) -> u64 {
        self.state = self.state.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let mut z = self.state;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        z ^ (z >> 31)
    }

    pub fn range(&mut self, lo: u32, hi_exclusive: u32) -> u32 {
        if hi_exclusive <= lo {
            return lo;
        }
        lo + (self.next_u64() % u64::from(hi_exclusive - lo)) as u32
    }
}

#[derive(Default)]
pub struct HitTracker {
    counts: HashMap<&'static str, u64>,
}

impl HitTracker {
    pub fn hit(&mut self, key: &'static str) {
        *self.counts.entry(key).or_insert(0) += 1;
    }

    pub fn require_all(&self, required: &[&'static str]) -> Result<(), Vec<&'static str>> {
        let missing: Vec<&'static str> = required
            .iter()
            .copied()
            .filter(|k| self.counts.get(k).copied().unwrap_or(0) == 0)
            .collect();
        if missing.is_empty() {
            Ok(())
        } else {
            Err(missing)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lost_wakeup_mutant_catches_race() {
        let trace = [3u8, 0, 1, 4, 5]; // TrySleep, ProdWrite, CheckDoorbell, SetSleep, Recheck
        let mut safe = DxcaEphyraRunResult::default();
        let rc = unsafe {
            dxca_ephyra_ring_run_trace(2, 0, trace.as_ptr(), trace.len() as u32, &mut safe)
        };
        assert_eq!(rc, 0);
        assert_eq!(safe.ok, 1);

        let mut mutant = DxcaEphyraRunResult::default();
        let rc_m = unsafe {
            dxca_ephyra_ring_run_trace(2, 1, trace.as_ptr(), trace.len() as u32, &mut mutant)
        };
        assert_eq!(rc_m, 0);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_LOST_WAKEUP);
    }

    #[test]
    fn early_reclaim_mutant_catches_uaf() {
        let trace = [0u8, 2, 3]; // StartRender, RetireSlab, ReclaimSlab
        let mut safe = DxcaEphyraRunResult::default();
        let rc = unsafe {
            dxca_ephyra_epoch_run_trace(4, 0, 0, trace.as_ptr(), trace.len() as u32, &mut safe)
        };
        assert_eq!(rc, 0);
        assert_eq!(safe.ok, 1);

        let mut mutant = DxcaEphyraRunResult::default();
        let rc_m = unsafe {
            dxca_ephyra_epoch_run_trace(4, 1, 0, trace.as_ptr(), trace.len() as u32, &mut mutant)
        };
        assert_eq!(rc_m, 0);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_USE_AFTER_FREE);
    }

    #[test]
    fn cursor_overlap_mutant_catches_race() {
        let trace = [1u8, 0, 3, 2, 0, 0, 0, 0]; // SafeLock, Advance, EndLock, OverlapLock, Wrap
        let args = [1u32; 8];
        let mut safe = DxcaEphyraRunResult::default();
        let rc = unsafe {
            dxca_ephyra_cursor_run_trace(
                4,
                1,
                0,
                trace.as_ptr(),
                args.as_ptr(),
                trace.len() as u32,
                &mut safe,
            )
        };
        assert_eq!(rc, 0);
        assert_eq!(safe.ok, 1);
        assert_eq!(safe.safe_lock_commits, 1);
        assert_eq!(safe.rejected_overlap_locks, 1);
        assert_eq!(safe.cursor_wraps, 1);

        let mut mutant = DxcaEphyraRunResult::default();
        let rc_m = unsafe {
            dxca_ephyra_cursor_run_trace(
                4,
                1,
                1,
                trace.as_ptr(),
                args.as_ptr(),
                trace.len() as u32,
                &mut mutant,
            )
        };
        assert_eq!(rc_m, 0);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_CURSOR_OVERLAP);
    }
}
