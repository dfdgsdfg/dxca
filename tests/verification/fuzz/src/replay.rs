use std::fs;
use std::path::Path;

pub fn save_trace(path: &Path, driver: &str, seed: u64, case_idx: u32, actions: &[u8]) -> std::io::Result<()> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    let body: Vec<String> = actions.iter().map(|a| a.to_string()).collect();
    let content = format!(
        "# dxca-v1 driver={driver} seed={seed} case={case_idx}\n{}\n",
        body.join(" ")
    );
    fs::write(path, content)
}

pub fn load_trace(path: &Path) -> Result<Vec<u8>, String> {
    let text = fs::read_to_string(path).map_err(|e| format!("failed to read {path:?}: {e}"))?;
    let mut actions = Vec::new();
    for line in text.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() || trimmed.starts_with('#') {
            continue;
        }
        for tok in trimmed.split_whitespace() {
            let val: u8 = tok
                .parse()
                .map_err(|e| format!("invalid action token '{tok}': {e}"))?;
            actions.push(val);
        }
    }
    Ok(actions)
}
