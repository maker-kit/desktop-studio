//! XTSRC（f32 线段）→ XTPV1（按层、相对层原点 u16 量化）。
//! 头 64 B | 层表 16 B × 层数 | 线段区（每段 12 B = 3 个 u32 字）：
//!   word0 = x0 | y0<<16, word1 = x1 | y1<<16, word2 = meta | layer<<16
//!   meta = type(3b) | width(5b) | speed(8b)；坐标 = 层原点 + q * quant_mm
use crate::{le_f32, le_u32, Summary};
use std::fs::{rename, File};
use std::io::{BufReader, BufWriter, Read, Seek, SeekFrom, Write};

const QUANT_MM: f32 = 0.01;
const HEADER_BYTES: u64 = 64;

pub fn pack(input: &str, output: &str) -> Result<Summary, String> {
    let mut reader = BufReader::with_capacity(1 << 20, File::open(input).map_err(|e| e.to_string())?);
    let mut head = [0u8; 16];
    reader.read_exact(&mut head).map_err(|e| e.to_string())?;
    if &head[0..4] != b"XTSR" || le_u32(&head, 4) != 1 {
        return Err("not an XTSRC v1 file".into());
    }
    let layer_count = le_u32(&head, 8) as usize;
    let temp = format!("{output}.partial");
    let mut writer = BufWriter::with_capacity(1 << 20, File::create(&temp).map_err(|e| e.to_string())?);
    let segment_start = HEADER_BYTES + 16 * layer_count as u64;
    writer.seek(SeekFrom::Start(segment_start)).map_err(|e| e.to_string())?;

    let mut table = Vec::with_capacity(layer_count * 16);
    let (mut total, mut min, mut max) = (0u64, [f32::MAX; 3], [f32::MIN; 3]);
    for layer in 0..layer_count {
        let mut lh = [0u8; 8];
        reader.read_exact(&mut lh).map_err(|e| e.to_string())?;
        let (z, count) = (le_f32(&lh, 0), le_u32(&lh, 4) as usize);
        let mut raw = vec![0u8; count * 20];
        reader.read_exact(&mut raw).map_err(|e| e.to_string())?;
        let (mut ox, mut oy, mut hx, mut hy) = (f32::MAX, f32::MAX, f32::MIN, f32::MIN);
        for s in raw.chunks_exact(20) {
            for k in 0..2 {
                let (x, y) = (le_f32(s, k * 8), le_f32(s, k * 8 + 4));
                ox = ox.min(x); oy = oy.min(y); hx = hx.max(x); hy = hy.max(y);
            }
        }
        if count == 0 { ox = 0.0; oy = 0.0; hx = 0.0; hy = 0.0; }
        if (hx - ox).max(hy - oy) / QUANT_MM > 65535.0 {
            return Err(format!("layer {layer} extent exceeds u16 range"));
        }
        let mut block = Vec::with_capacity(count * 12);
        let q = |v: f32, o: f32| (((v - o) / QUANT_MM).round() as i64).clamp(0, 65535) as u32;
        for s in raw.chunks_exact(20) {
            let meta = u16::from_le_bytes([s[16], s[17]]) as u32;
            let w0 = q(le_f32(s, 0), ox) | (q(le_f32(s, 4), oy) << 16);
            let w1 = q(le_f32(s, 8), ox) | (q(le_f32(s, 12), oy) << 16);
            let w2 = meta | ((layer as u32) << 16);
            for w in [w0, w1, w2] { block.extend_from_slice(&w.to_le_bytes()); }
        }
        writer.write_all(&block).map_err(|e| e.to_string())?;
        for v in [ox, oy, z] { table.extend_from_slice(&v.to_le_bytes()); }
        table.extend_from_slice(&(count as u32).to_le_bytes());
        total += count as u64;
        min = [min[0].min(ox), min[1].min(oy), min[2].min(z)];
        max = [max[0].max(hx), max[1].max(hy), max[2].max(z)];
    }
    let mut header = [0u8; HEADER_BYTES as usize];
    header[0..4].copy_from_slice(b"XTPV");
    header[4..8].copy_from_slice(&1u32.to_le_bytes());
    header[8..12].copy_from_slice(&(layer_count as u32).to_le_bytes());
    header[12..16].copy_from_slice(&12u32.to_le_bytes());
    header[16..24].copy_from_slice(&total.to_le_bytes());
    header[24..28].copy_from_slice(&QUANT_MM.to_le_bytes());
    for (i, v) in min.iter().chain(max.iter()).enumerate() { header[32 + i * 4..36 + i * 4].copy_from_slice(&v.to_le_bytes()); }
    writer.seek(SeekFrom::Start(0)).map_err(|e| e.to_string())?;
    writer.write_all(&header).map_err(|e| e.to_string())?;
    writer.write_all(&table).map_err(|e| e.to_string())?;
    writer.flush().map_err(|e| e.to_string())?;
    drop(writer);
    rename(&temp, output).map_err(|e| e.to_string())?;
    Ok(Summary { count: total, bytes: segment_start + total * 12 })
}
