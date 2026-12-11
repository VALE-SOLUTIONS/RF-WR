// Compiles the C reference. SIGNALSCOUT_SRC=<SignalScout>/firmware-src uses SignalScout's own headers;
// otherwise RF-WR's copies, which tests/test_signalscout_parity.py keeps byte-identical to them.
use std::path::PathBuf;

fn main() {
    let family = "main/families/c5_c6_c61";
    let root = match std::env::var("SIGNALSCOUT_SRC") {
        Ok(src) => PathBuf::from(src),
        Err(_) => PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap()).join(".."),
    };
    cc::Build::new().file("c/reference.c").include(root.join(family)).flag_if_supported("-std=c11").warnings(false).compile("reference");
    // scout_video.h needs the LCD driver's header for its layout constants; RF-WR's copy serves both trees.
    let here = PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap()).join("..");
    cc::Build::new().file("c/video_reference.c").include(root.join(family))
        .include(here.join("components/cyd_c5/include")).include(here.join("tests/scout/stubs"))
        .flag_if_supported("-std=gnu11").warnings(false).compile("video_reference");
    println!("cargo:rerun-if-changed=c");
    println!("cargo:rerun-if-changed={}", root.join(family).display());
    println!("cargo:rerun-if-env-changed=SIGNALSCOUT_SRC");
}
