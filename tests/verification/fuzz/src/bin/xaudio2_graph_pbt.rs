use dxca_ephyra::replay::{load_trace, save_trace};
use dxca_ephyra::{dxca_ephyra_xaudio2_run_trace, DxcaEphyraRunResult, HitTracker, SplitMix64};
use std::env;
use std::path::PathBuf;

fn main() {
    let args: Vec<String> = env::args().skip(1).collect();
    if args.len() >= 2 && args[0] == "--replay" {
        let actions = load_trace(&PathBuf::from(&args[1])).expect("load trace");
        let mut res = DxcaEphyraRunResult::default();
        let rc = unsafe {
            dxca_ephyra_xaudio2_run_trace(
                4,
                64,
                0,
                actions.as_ptr(),
                actions.len() as u32,
                &mut res,
            )
        };
        assert_eq!(rc, 0);
        assert_eq!(res.ok, 1, "replay failed at step {}", res.fail_step);
        println!("xaudio2_graph_pbt replay ok: {} steps", actions.len());
        return;
    }

    let seed: u64 = args.first().and_then(|s| s.parse().ok()).unwrap_or(12345);
    let cases: u32 = args.get(1).and_then(|s| s.parse().ok()).unwrap_or(500);
    let save_idx: Option<(u32, PathBuf)> = if args.len() >= 5 && args[2] == "--save-case" {
        Some((args[3].parse().expect("case idx"), PathBuf::from(&args[4])))
    } else {
        None
    };

    assert!(cases > 0, "cases must be > 0");
    let mut rng = SplitMix64::new(seed);
    let mut hits = HitTracker::default();

    for c in 0..cases {
        let mut trace = Vec::with_capacity(48);
        for _ in 0..48 {
            let act = rng.range(0, 7) as u8;
            trace.push(act);
            match act {
                0 => hits.hit("submit"),
                1 => hits.hit("flush"),
                2 => hits.hit("route_submix"),
                3 => hits.hit("route_master"),
                4 => hits.hit("process"),
                5 => hits.hit("destroy_submix"),
                6 => hits.hit("destroy_source"),
                _ => {}
            }
        }
        if let Some((target_c, ref path)) = save_idx {
            if c == target_c {
                save_trace(path, "xaudio2_graph_pbt", seed, c, &trace).expect("save trace");
            }
        }
        let mut res = DxcaEphyraRunResult::default();
        let rc = unsafe {
            dxca_ephyra_xaudio2_run_trace(
                4,
                64,
                0,
                trace.as_ptr(),
                trace.len() as u32,
                &mut res,
            )
        };
        assert_eq!(rc, 0);
        assert_eq!(res.ok, 1, "case {c} failed at step {}", res.fail_step);
        if res.xa2_buffers_processed > 0 {
            hits.hit("processed");
        }
    }

    hits.require_all(&[
        "submit",
        "flush",
        "route_submix",
        "route_master",
        "process",
        "destroy_submix",
        "destroy_source",
        "processed",
    ])
    .expect("missing required scenarios");
    println!("xaudio2_graph_pbt ok: seed={seed} cases={cases}");
}
