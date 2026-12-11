// Compiles the C reference. SIGNALSCOUT_SRC=<SignalScout>/firmware-src uses SignalScout's own headers;
// otherwise RF-WR's copies, which tests/test_signalscout_parity.py keeps byte-identical to them.
use std::path::PathBuf;

fn main() {
    let family = "main/families/c5_c6_c61";
    let root = match std::env::var("SIGNALSCOUT_SRC") {
        Ok(src) => PathBuf::from(src),
        Err(_) => PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap()).join(".."),
    };
    cc::Build::new().file("c/reference.c").include(root.join(family)).flag_if_supported("-std=c11").compile("reference");
    println!("cargo:rerun-if-changed=c/reference.c");
    println!("cargo:rerun-if-changed={}", root.join(family).display());
    println!("cargo:rerun-if-env-changed=SIGNALSCOUT_SRC");
}
