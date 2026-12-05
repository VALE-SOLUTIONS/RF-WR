// SPDX-License-Identifier: GPL-3.0-only
//! rfwr-pack merge <build-dir> <out.bin>
//! rfwr-pack page <template.html> <esptool-js.js> <out.html> [label=firmware.bin ...]
use std::{env, fs, path::Path, process::ExitCode};

/// Offset/file pairs from an ESP-IDF `flash_args` file (option lines start with `--`).
fn parse_flash_args(text: &str) -> Result<Vec<(u32, String)>, String> {
    let mut parts = Vec::new();
    for line in text.lines().map(str::trim).filter(|l| !l.is_empty() && !l.starts_with("--")) {
        let (addr, file) = line.split_once(char::is_whitespace).ok_or(format!("bad line: {line}"))?;
        let addr = addr.strip_prefix("0x").ok_or(format!("bad offset: {addr}"))?;
        parts.push((u32::from_str_radix(addr, 16).map_err(|e| e.to_string())?, file.trim().to_string()));
    }
    if parts.is_empty() { Err("no images in flash_args".into()) } else { Ok(parts) }
}

/// One image from offset 0, gaps filled with 0xFF (erased flash). Overlap is an error.
fn merge(mut parts: Vec<(u32, Vec<u8>)>) -> Result<Vec<u8>, String> {
    parts.sort_by_key(|p| p.0);
    let mut out: Vec<u8> = Vec::new();
    for (addr, data) in parts {
        let addr = addr as usize;
        if data.is_empty() { return Err(format!("empty image at {addr:#x}")); }
        if addr < out.len() { return Err(format!("image at {addr:#x} overlaps the previous one")); }
        out.resize(addr, 0xFF);
        out.extend_from_slice(&data);
    }
    Ok(out)
}

fn base64(data: &[u8]) -> String {
    const T: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut s = String::with_capacity(data.len().div_ceil(3) * 4);
    for c in data.chunks(3) {
        let n = (c[0] as u32) << 16 | (*c.get(1).unwrap_or(&0) as u32) << 8 | *c.get(2).unwrap_or(&0) as u32;
        for i in 0..4 {
            s.push(if i <= c.len() { T[(n >> (18 - 6 * i) & 63) as usize] as char } else { '=' });
        }
    }
    s
}

/// Fill the template: esptool-js goes in verbatim, each firmware becomes a base64 block.
fn page(template: &str, js: &str, firmware: &[(String, Vec<u8>)]) -> Result<String, String> {
    if js.contains("</script") { return Err("esptool-js contains </script".into()); }
    let blocks: String = firmware.iter().map(|(label, data)| {
        let label = label.replace(['"', '<', '>', '&'], "");
        format!("<script type=\"application/octet-stream\" class=\"fw\" data-label=\"{label}\" data-size=\"{}\">{}</script>\n", data.len(), base64(data))
    }).collect();
    for key in ["<!--ESPTOOL_JS-->", "<!--FIRMWARE-->"] {
        if template.matches(key).count() != 1 { return Err(format!("template needs exactly one {key}")); }
    }
    Ok(template
        .replace("<!--ESPTOOL_JS-->", &format!("<script type=\"text/plain\" id=\"esptool\">{js}</script>"))
        .replace("<!--FIRMWARE-->", &blocks))
}

fn run(args: &[String]) -> Result<String, String> {
    let read = |p: &str| fs::read(p).map_err(|e| format!("{p}: {e}"));
    let text = |p: &str| fs::read_to_string(p).map_err(|e| format!("{p}: {e}"));
    match args.first().map(String::as_str) {
        Some("merge") if args.len() == 3 => {
            let dir = Path::new(&args[1]);
            let parts = parse_flash_args(&text(&dir.join("flash_args").to_string_lossy())?)?;
            let parts = parts.into_iter().map(|(a, f)| Ok((a, read(&dir.join(f).to_string_lossy())?))).collect::<Result<_, String>>()?;
            let image = merge(parts)?;
            fs::write(&args[2], &image).map_err(|e| e.to_string())?;
            Ok(format!("{} ({} bytes)", args[2], image.len()))
        }
        Some("page") if args.len() >= 4 => {
            let fw = args[4..].iter().map(|a| {
                let (label, path) = a.split_once('=').ok_or(format!("expected label=file, got {a}"))?;
                Ok((label.to_string(), read(path)?))
            }).collect::<Result<Vec<_>, String>>()?;
            let html = page(&text(&args[1])?, &text(&args[2])?, &fw)?;
            fs::write(&args[3], &html).map_err(|e| e.to_string())?;
            Ok(format!("{} ({} bytes, {} firmware)", args[3], html.len(), fw.len()))
        }
        _ => Err("usage: rfwr-pack merge <build-dir> <out.bin> | page <template> <esptool-js> <out.html> [label=file.bin ...]".into()),
    }
}

fn main() -> ExitCode {
    match run(&env::args().skip(1).collect::<Vec<_>>()) {
        Ok(msg) => { println!("{msg}"); ExitCode::SUCCESS }
        Err(e) => { eprintln!("rfwr-pack: {e}"); ExitCode::FAILURE }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn flash_args_skips_options() {
        let t = "--flash_mode dio --flash_freq 80m\n0x2000 bootloader/bootloader.bin\n0x10000 app.bin\n";
        assert_eq!(parse_flash_args(t).unwrap(), [(0x2000, "bootloader/bootloader.bin".into()), (0x10000, "app.bin".into())]);
        assert!(parse_flash_args("--only options\n").is_err());
    }

    #[test]
    fn merge_pads_with_ff_and_orders() {
        let img = merge(vec![(6, vec![3, 4]), (2, vec![1, 2])]).unwrap();
        assert_eq!(img, [0xFF, 0xFF, 1, 2, 0xFF, 0xFF, 3, 4]);
    }

    #[test]
    fn merge_rejects_overlap_and_empty() {
        assert!(merge(vec![(0, vec![1, 2, 3]), (2, vec![9])]).is_err());
        assert!(merge(vec![(0, vec![])]).is_err());
    }

    #[test]
    fn base64_matches_rfc4648() {
        for (i, o) in [("", ""), ("f", "Zg=="), ("fo", "Zm8="), ("foo", "Zm9v"), ("foobar", "Zm9vYmFy")] {
            assert_eq!(base64(i.as_bytes()), o);
        }
    }

    #[test]
    fn page_fills_both_slots_once() {
        let t = "<!--ESPTOOL_JS--><!--FIRMWARE-->";
        let h = page(t, "x=1", &[("NiceMCU".into(), vec![1, 2, 3])]).unwrap();
        assert!(h.contains("id=\"esptool\">x=1<") && h.contains("data-label=\"NiceMCU\" data-size=\"3\">AQID<"));
        assert!(page("<!--FIRMWARE-->", "", &[]).is_err());
        assert!(page(t, "</script>", &[]).is_err());
    }
}
