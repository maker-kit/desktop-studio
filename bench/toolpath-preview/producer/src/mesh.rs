//! GLB（单网格，POSITION f32 vec3 + u32 索引）→ XTMS1：头 64 B + f32 xyz + u32 索引，对应 cavomesh-v1 的连续布局。
//! 法线不入文件，渲染端用屏幕空间导数得到平面法线（两端同法）。
use crate::{le_u32, Summary};
use std::fs::{read, rename, write};

pub fn pack(input: &str, output: &str) -> Result<Summary, String> {
    let glb = read(input).map_err(|e| e.to_string())?;
    if &glb[0..4] != b"glTF" { return Err("not a GLB".into()); }
    let json_len = le_u32(&glb, 12) as usize;
    let json = std::str::from_utf8(&glb[20..20 + json_len]).map_err(|e| e.to_string())?;
    let bin_at = 20 + json_len + 8;
    let (pos_off, pos_len) = view(json, 0)?;
    let (idx_off, idx_len) = view(json, 2)?;
    let positions = &glb[bin_at + pos_off..bin_at + pos_off + pos_len];
    let indices = &glb[bin_at + idx_off..bin_at + idx_off + idx_len];
    let (mut min, mut max) = ([f32::MAX; 3], [f32::MIN; 3]);
    for p in positions.chunks_exact(12) {
        for k in 0..3 { let v = f32::from_le_bytes(p[k * 4..k * 4 + 4].try_into().unwrap()); min[k] = min[k].min(v); max[k] = max[k].max(v); }
    }
    let mut out = vec![0u8; 64];
    out[0..4].copy_from_slice(b"XTMS");
    out[4..8].copy_from_slice(&1u32.to_le_bytes());
    out[8..12].copy_from_slice(&((pos_len / 12) as u32).to_le_bytes());
    out[12..16].copy_from_slice(&((idx_len / 4) as u32).to_le_bytes());
    for (i, v) in min.iter().chain(max.iter()).enumerate() { out[16 + i * 4..20 + i * 4].copy_from_slice(&v.to_le_bytes()); }
    out.extend_from_slice(positions);
    out.extend_from_slice(indices);
    let temp = format!("{output}.partial");
    write(&temp, &out).map_err(|e| e.to_string())?;
    rename(&temp, output).map_err(|e| e.to_string())?;
    Ok(Summary { count: (idx_len / 12) as u64, bytes: out.len() as u64 })
}

/// 读取第 n 个 bufferView 的 (byteOffset, byteLength)。只支持本 bench 的 GLB 布局，不是通用解析器。
fn view(json: &str, n: usize) -> Result<(usize, usize), String> {
    let views = json.split("\"bufferViews\":[").nth(1).ok_or("no bufferViews")?;
    let entry = views.split('}').nth(n).ok_or("bufferView missing")?;
    let number = |key: &str| -> Result<usize, String> {
        entry.split(key).nth(1).and_then(|s| s.trim_start_matches(':').split(|c: char| !c.is_ascii_digit()).next()).and_then(|s| s.parse().ok()).ok_or(format!("{key} missing"))
    };
    Ok((number("\"byteOffset\"")?, number("\"byteLength\"")?))
}
