# /// script
# requires-python = ">=3.10"
# ///
"""Build the test plugins (tests/plugins/*.wasm), which are committed.

Needs a clang that targets wasm32 and wasm-ld (Homebrew's llvm and lld,
or LLVM's own releases): CLANG names it if it's not on PATH.

    $ uv run tests/plugins/build.py
"""
import os
import pathlib
import shutil
import subprocess
import sys

here = pathlib.Path(__file__).resolve().parent
examples = here.parent.parent / "plugins" / "examples"

def clang():
    if os.environ.get("CLANG"):
        return os.environ["CLANG"]
    for c in ["/opt/homebrew/opt/llvm/bin/clang", "/usr/local/opt/llvm/bin/clang"]:
        if os.path.exists(c):
            return c
    return shutil.which("clang") or sys.exit("build.py: no clang (set CLANG)")

def build(src, out, *flags):
    # -I the source's directory, where prospero_manifest finds its file
    cmd = [clang(), "--target=wasm32", "-O2", "-nostdlib", "-Wl,--no-entry",
           "-Wl,--strip-debug", "-Wall", "-Wextra", "-I", str(src.parent),
           *flags, "-o", str(out), str(src)]
    print(" ".join(cmd))
    subprocess.run(cmd, check=True)

build(here / "testplug.c", here / "testplug.wasm")
build(here / "testtool.c", here / "testtool.wasm")
build(here / "testagent.c", here / "testagent.wasm")
build(examples / "nogrep.c", here / "nogrep.wasm")
build(examples / "audit.c", here / "audit.wasm")
build(examples / "brave.c", here / "brave.wasm")
build(examples / "github.c", here / "github.wasm")
build(examples / "outline.c", here / "outline.wasm")
for macro in ["WASI", "WRONGSIG", "UNKNOWN"]:
    build(here / "refused.c", here / f"refused-{macro.lower()}.wasm",
          f"-D{macro}=1", "-Wl,--export=prospero_on_tool_call")
