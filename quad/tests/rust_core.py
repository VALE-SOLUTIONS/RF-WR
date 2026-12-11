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
    lib = next((crate / "target" / "release").glob("*fpv_scout_core.*"))
    # The prebuilt compiler_builtins references it; panic = "abort" never calls it.
    eh = Path(tempfile.mkdtemp()) / "eh.c"
    eh.write_text("void rust_eh_personality(void) {}\n", encoding="utf-8")
    return [str(eh), str(lib), "-lm"]
