//! XTPS（f32 xyz + u32 rgba）→ XTPT1：头 64 B（含包围盒）+ 16 B 点记录，GPU 可直接作为实例缓冲。
use crate::{le_f32, le_u32, Summary};
use std::fs::{read, rename, write};

pub fn pack(input: &str, output: &str) -> Result<Summary, String> {
    let data = read(input).map_err(|e| e.to_string())?;
    if &data[0..4] != b"XTPS" || le_u32(&data, 4) != 1 { return Err("not an XTPS v1 file".into()); }
    let count = le_u32(&data, 8) as usize;
    let body = &data[16..16 + count * 16];
    let (mut min, mut max) = ([f32::MAX; 3], [f32::MIN; 3]);
    for p in body.chunks_exact(16) {
        for k in 0..3 { let v = le_f32(p, k * 4); min[k] = min[k].min(v); max[k] = max[k].max(v); }
    }
    let mut out = vec![0u8; 64];
    out[0..4].copy_from_slice(b"XTPT");
    out[4..8].copy_from_slice(&1u32.to_le_bytes());
    out[8..12].copy_from_slice(&(count as u32).to_le_bytes());
    for (i, v) in min.iter().chain(max.iter()).enumerate() { out[16 + i * 4..20 + i * 4].copy_from_slice(&v.to_le_bytes()); }
    out.extend_from_slice(body);
    let temp = format!("{output}.partial");
    write(&temp, &out).map_err(|e| e.to_string())?;
    rename(&temp, output).map_err(|e| e.to_string())?;
    Ok(Summary { count: count as u64, bytes: out.len() as u64 })
}
