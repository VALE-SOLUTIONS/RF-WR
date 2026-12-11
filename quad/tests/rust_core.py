"""Host build of rust-scout for the C host tests: scout_quad.h's logic is Rust now (rust-scout/src/quad.rs)."""
from functools import lru_cache
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


@lru_cache(maxsize=None)
def link_args():
    """Arguments to append after the C sources: the host staticlib, plus what a no_std staticlib leaves open."""
    crate = ROOT / "rust-scout"
    subprocess.run(["cargo", "build", "--release", "--locked", "--manifest-path", str(crate / "Cargo.toml")],
                   check=True, capture_output=True)
    # The staticlib only: the crate also emits an .rlib (for the firmware app), which C cannot link.
    out = crate / "target" / "release"
    lib = next(p for p in (out / "libfpv_scout_core.a", out / "fpv_scout_core.lib") if p.exists())
    # The prebuilt compiler_builtins references it; panic = "abort" never calls it.
    eh = Path(tempfile.mkdtemp()) / "eh.c"
    eh.write_text("void rust_eh_personality(void) {}\n", encoding="utf-8")
    return [str(eh), str(lib), "-lm"]
