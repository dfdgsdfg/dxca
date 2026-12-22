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
    pub capture_overruns: u32,
    pub hot_switch_reconfigs: u32,
    pub wasapi_events_signaled: u32,
    pub asio_buffer_switches: u32,
    pub midi_events_dropped: u32,
    pub xa2_buffers_processed: u32,
    pub capture_write_offset: u32,
    pub capture_read_offset: u32,
}

pub const VIOL_OK: u32 = 0;
pub const VIOL_RING_BOUNDS: u32 = 1;
pub const VIOL_LOST_WAKEUP: u32 = 2;
pub const VIOL_USE_AFTER_FREE: u32 = 3;
pub const VIOL_CURSOR_OVERLAP: u32 = 4;
pub const VIOL_CAPTURE_OVERFLOW: u32 = 5;
pub const VIOL_STALE_RATE_MIX: u32 = 6;
pub const VIOL_WASAPI_PADDING: u32 = 7;
pub const VIOL_ASIO_DISPOSE_RACE: u32 = 8;
pub const VIOL_MIDI_FIFO_OVERFLOW: u32 = 9;
pub const VIOL_XA2_DANGLING_SEND: u32 = 10;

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

    pub fn dxca_ephyra_capture_run_trace(
        capacity: u32,
        max_write: u32,
        allow_overflow_corrupt: u8,
        actions: *const u8,
        args: *const u32,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;

    pub fn dxca_ephyra_hotswitch_run_trace(
        max_switches: u32,
        allow_stale_mix: u8,
        actions: *const u8,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;

    pub fn dxca_ephyra_wasapi_run_trace(
        buffer_frames: u32,
        max_total: u32,
        allow_unsafe_overflow: u8,
        actions: *const u8,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;

    pub fn dxca_ephyra_asio_run_trace(
        max_switches: u32,
        allow_unsafe_dispose: u8,
        actions: *const u8,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;

    pub fn dxca_ephyra_midi_in_run_trace(
        max_queue: u32,
        max_events: u32,
        allow_unsafe_overflow: u8,
        actions: *const u8,
        action_count: u32,
        out_result: *mut DxcaEphyraRunResult,
    ) -> i32;

    pub fn dxca_ephyra_xaudio2_run_trace(
        max_queue: u32,
        max_processed: u32,
        allow_unsafe_destroy: u8,
        actions: *const u8,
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

    #[test]
    fn capture_overrun_mutant_catches_overflow() {
        let trace = [0u8, 0];
        let args = [4u32, 2u32];
        let mut safe = DxcaEphyraRunResult::default();
        let mut mutant = DxcaEphyraRunResult::default();
        unsafe {
            assert_eq!(
                dxca_ephyra_capture_run_trace(4, 8, 0, trace.as_ptr(), args.as_ptr(), 2, &mut safe),
                0
            );
            assert_eq!(
                dxca_ephyra_capture_run_trace(4, 8, 1, trace.as_ptr(), args.as_ptr(), 2, &mut mutant),
                0
            );
        }
        assert_eq!(safe.ok, 1);
        assert_eq!(safe.capture_overruns, 1);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_CAPTURE_OVERFLOW);
    }

    #[test]
    fn hot_switch_mutant_catches_stale_mix() {
        let trace = [0u8, 2, 1];
        let mut safe = DxcaEphyraRunResult::default();
        let mut mutant = DxcaEphyraRunResult::default();
        unsafe {
            assert_eq!(dxca_ephyra_hotswitch_run_trace(2, 0, trace.as_ptr(), 3, &mut safe), 0);
            assert_eq!(dxca_ephyra_hotswitch_run_trace(2, 1, trace.as_ptr(), 3, &mut mutant), 0);
        }
        assert_eq!(safe.ok, 1);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_STALE_RATE_MIX);
    }

    #[test]
    fn wasapi_padding_mutant_catches_overflow() {
        let trace = [3u8, 3, 3];
        let mut safe = DxcaEphyraRunResult::default();
        let mut mutant = DxcaEphyraRunResult::default();
        unsafe {
            assert_eq!(dxca_ephyra_wasapi_run_trace(2, 4, 0, trace.as_ptr(), 3, &mut safe), 0);
            assert_eq!(dxca_ephyra_wasapi_run_trace(2, 4, 1, trace.as_ptr(), 3, &mut mutant), 0);
        }
        assert_eq!(safe.ok, 1);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_WASAPI_PADDING);
    }

    #[test]
    fn asio_dispose_mutant_catches_race() {
        let trace = [0u8, 1, 2, 5];
        let mut safe = DxcaEphyraRunResult::default();
        let mut mutant = DxcaEphyraRunResult::default();
        unsafe {
            assert_eq!(dxca_ephyra_asio_run_trace(2, 0, trace.as_ptr(), 4, &mut safe), 0);
            assert_eq!(dxca_ephyra_asio_run_trace(2, 1, trace.as_ptr(), 4, &mut mutant), 0);
        }
        assert_eq!(safe.ok, 1);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_ASIO_DISPOSE_RACE);
    }

    #[test]
    fn midi_fifo_mutant_catches_overflow() {
        let trace = [0u8, 3, 3, 3];
        let mut safe = DxcaEphyraRunResult::default();
        let mut mutant = DxcaEphyraRunResult::default();
        unsafe {
            assert_eq!(dxca_ephyra_midi_in_run_trace(2, 4, 0, trace.as_ptr(), 4, &mut safe), 0);
            assert_eq!(dxca_ephyra_midi_in_run_trace(2, 4, 1, trace.as_ptr(), 4, &mut mutant), 0);
        }
        assert_eq!(safe.ok, 1);
        assert_eq!(safe.midi_events_dropped, 1);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_MIDI_FIFO_OVERFLOW);
    }

    #[test]
    fn xaudio2_graph_mutant_catches_dangling_send() {
        let trace = [2u8, 5];
        let mut safe = DxcaEphyraRunResult::default();
        let mut mutant = DxcaEphyraRunResult::default();
        unsafe {
            assert_eq!(dxca_ephyra_xaudio2_run_trace(2, 2, 0, trace.as_ptr(), 2, &mut safe), 0);
            assert_eq!(dxca_ephyra_xaudio2_run_trace(2, 2, 1, trace.as_ptr(), 2, &mut mutant), 0);
        }
        assert_eq!(safe.ok, 1);
        assert_eq!(mutant.ok, 0);
        assert_eq!(mutant.violation_code, VIOL_XA2_DANGLING_SEND);
    }
}
