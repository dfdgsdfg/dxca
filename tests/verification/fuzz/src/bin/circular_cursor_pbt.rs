use dxca_ephyra::replay::{load_trace_with_args, save_trace_with_args};
use dxca_ephyra::{dxca_ephyra_cursor_run_trace, DxcaEphyraRunResult, HitTracker, SplitMix64};
use std::env;
use std::path::PathBuf;

fn main() {
    let args: Vec<String> = env::args().skip(1).collect();
    if args.len() >= 2 && args[0] == "--replay" {
        let (actions, len_args) =
            load_trace_with_args(&PathBuf::from(&args[1]), 1u32).expect("load trace");
        let mut res = DxcaEphyraRunResult::default();
        let rc = unsafe {
            dxca_ephyra_cursor_run_trace(
                8,
                2,
                0,
                actions.as_ptr(),
                len_args.as_ptr(),
                actions.len() as u32,
                &mut res,
            )
        };
        assert_eq!(rc, 0);
        assert_eq!(res.ok, 1, "replay failed at step {}", res.fail_step);
        println!("circular_cursor_pbt replay ok: {} steps", actions.len());
        return;
    }

    let seed: u64 = args.first().and_then(|s| s.parse().ok()).unwrap_or(12345);
    let cases: u32 = args.get(1).and_then(|s| s.parse().ok()).unwrap_or(1000);
    let save_idx: Option<(u32, PathBuf)> = if args.len() >= 5 && args[2] == "--save-case" {
        Some((args[3].parse().expect("case idx"), PathBuf::from(&args[4])))
    } else {
        None
    };

    assert!(cases > 0, "cases must be > 0");
    let mut rng = SplitMix64::new(seed);
    let mut hits = HitTracker::default();

    for c in 0..cases {
        let mut trace = Vec::with_capacity(40);
        let mut lock_args = Vec::with_capacity(40);
        for _ in 0..40 {
            let act = rng.range(0, 4) as u8;
            let lock_len = rng.range(1, 9);
            trace.push(act);
            lock_args.push(lock_len);
            match act {
                0 => hits.hit("advance_play"),
                1 => hits.hit("safe_lock"),
                2 => hits.hit("overlap_lock"),
                3 => hits.hit("end_lock"),
                _ => {}
            }
        }
        if let Some((target_c, ref path)) = save_idx {
            if c == target_c {
                save_trace_with_args(path, "circular_cursor_pbt", seed, c, &trace, &lock_args)
                    .expect("save trace");
            }
        }
        let mut res = DxcaEphyraRunResult::default();
        let rc = unsafe {
            dxca_ephyra_cursor_run_trace(
                8,
                2,
                0,
                trace.as_ptr(),
                lock_args.as_ptr(),
                trace.len() as u32,
                &mut res,
            )
        };
        assert_eq!(rc, 0);
        assert_eq!(res.ok, 1, "case {c} failed at step {}", res.fail_step);
        if res.cursor_wraps > 0 {
            hits.hit("wrap");
        }
    }

    hits.require_all(&["advance_play", "safe_lock", "overlap_lock", "end_lock", "wrap"])
        .expect("missing required scenarios");
    println!("circular_cursor_pbt ok: seed={seed} cases={cases}");
}
