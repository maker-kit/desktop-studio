//! 独立进程：把源资产（未量化刀路 / 点云 / GLB）写成紧凑预览文件，完成后在 stdout 打印一行 JSON。
//! 两个原型都只通过本进程拿数据，格式见《Qt 与 Electron 刀路预览选型实验》的预览文件格式一节。
mod mesh;
mod points;
mod toolpath;

use std::time::Instant;

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() != 4 {
        eprintln!("usage: slicer-sim <toolpath|points|mesh> <input> <output>");
        std::process::exit(2);
    }
    let start = Instant::now();
    let result = match args[1].as_str() {
        "toolpath" => toolpath::pack(&args[2], &args[3]),
        "points" => points::pack(&args[2], &args[3]),
        "mesh" => mesh::pack(&args[2], &args[3]),
        other => Err(format!("unknown kind {other}")),
    };
    match result {
        Ok(summary) => println!(
            "{{\"done\":true,\"kind\":\"{}\",\"output\":\"{}\",\"count\":{},\"bytes\":{},\"ms\":{:.1}}}",
            args[1], args[3], summary.count, summary.bytes, start.elapsed().as_secs_f64() * 1000.0
        ),
        Err(error) => {
            eprintln!("slicer-sim: {error}");
            std::process::exit(1);
        }
    }
}

pub struct Summary {
    pub count: u64,
    pub bytes: u64,
}

pub fn le_u32(bytes: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(bytes[at..at + 4].try_into().unwrap())
}
pub fn le_f32(bytes: &[u8], at: usize) -> f32 {
    f32::from_le_bytes(bytes[at..at + 4].try_into().unwrap())
}
