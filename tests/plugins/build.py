# /// script
# requires-python = ">=3.10"
# ///
"""Build the test plugins (tests/plugins/*.wasm), which are committed, but
for golang.wasm, whose 3 MB are not: scenarios leave it out where it is missing.

Needs a clang that targets wasm32 and wasm64, and wasm-ld (Homebrew's llvm and lld,
or LLVM's own releases): CLANG names it if it's not on PATH. libc.wasm
also needs wasi-libc (Homebrew's wasi-libc, or WASI_SYSROOT names its
sysroot), rust.wasm rustc with its std for wasm32-wasip1 (RUSTC
names it), moon.wasm MoonBit's moon, golang.wasm Go, and the Wasm GC ones written as
text (*.wat) wasm-tools: without them, those stay as they are. Names
given build only those plugins.

    $ uv run tests/plugins/build.py
    $ uv run tests/plugins/build.py rust
"""
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

here = pathlib.Path(__file__).resolve().parent
examples = here.parent.parent / "plugins" / "examples"
only = sys.argv[1:]

def clang():
    if os.environ.get("CLANG"):
        return os.environ["CLANG"]
    for c in ["/opt/homebrew/opt/llvm/bin/clang", "/usr/local/opt/llvm/bin/clang"]:
        if os.path.exists(c):
            return c
    return shutil.which("clang") or sys.exit("build.py: no clang (set CLANG)")

def wanted(out):
    return not only or out.stem in only

def run(cmd, cwd=None, env=None):
    print(" ".join(cmd))
    subprocess.run(cmd, check=True, cwd=cwd, env=env)

def build(src, out, *flags, target="wasm32"):
    # -I the source's directory, where prospero_manifest finds its file
    if wanted(out):
        run([clang(), f"--target={target}", "-O2", "-nostdlib", "-Wl,--no-entry",
             "-Wl,--strip-debug", "-Wall", "-Wextra", "-I", str(src.parent),
             *flags, "-o", str(out), str(src)])

# With its debug info, whose paths are as if this repository were /prospero,
# so that they don't say where it was built
def builddebug(src, out, *flags, target="wasm32"):
    if wanted(out):
        root = here.parent.parent
        run([clang(), f"--target={target}", "-g", "-nostdlib", "-Wl,--no-entry",
             "--no-wasm-opt", "-Wall", "-Wextra", f"-ffile-prefix-map={root}=/prospero",
             "-fdebug-compilation-dir=/prospero", "-I", str(src.parent), *flags,
             "-o", str(out), str(src.relative_to(root))], cwd=root)

def sysroot():
    for s in [os.environ.get("WASI_SYSROOT"), "/opt/homebrew/share/wasi-sysroot",
              "/usr/local/share/wasi-sysroot", "/usr/share/wasi-sysroot"]:
        if s and os.path.isdir(os.path.join(s, "lib", "wasm32-wasip1")):
            return s
    return None

# A WASI reactor, against wasi-libc: -nodefaultlibs, as Homebrew's LLVM
# has no compiler-rt builtins for wasm32
def buildlibc(src, out):
    s = sysroot()
    if not wanted(out):
        return
    elif not s:
        print(f"build.py: no wasi-libc (set WASI_SYSROOT), so {out.name} stays")
        return
    run([clang(), "--target=wasm32-wasip1", f"--sysroot={s}", "-mexec-model=reactor",
         "-nodefaultlibs", "-O2", "-Wl,--strip-debug", "-Wall", "-Wextra",
         "-I", str(src.parent), "-o", str(out), str(src), "-lc"])

# rustc, and the flags to link with: its own rust-lld (rustup's), or
# wasm-ld (as Debian's and Ubuntu's rustc has none)
def rustc():
    r = os.environ.get("RUSTC") or shutil.which("rustc")
    if not r:
        return None, []
    got  = subprocess.run([r, "--print", "sysroot"], capture_output=True, text=True)
    root = pathlib.Path(got.stdout.strip()) / "lib" / "rustlib"
    if got.returncode or not (root / "wasm32-wasip1").is_dir():
        return None, []
    own = any(root.glob("*/bin/rust-lld")) or not shutil.which("wasm-ld")
    return r, [] if own else ["-C", "linker=wasm-ld"]

def buildrust(src, out):
    r, flags = rustc()
    if not wanted(out):
        return
    elif not r:
        print(f"build.py: no rustc with wasm32-wasip1's std (set RUSTC), "
              f"so {out.name} stays")
        return
    # From its folder, so that its panics name lib.rs, not where it was built
    run([r, "--edition", "2021", "--target", "wasm32-wasip1", "--crate-type", "cdylib",
         "-C", "opt-level=2", "-C", "strip=debuginfo", *flags, "-o", str(out), src.name],
        cwd=src.parent)

# Go's own runtime, os and net, its manifest added as addmanifest.py does
def buildgo(src, out):
    if not wanted(out):
        return
    elif not shutil.which("go"):
        print(f"build.py: no go, so {out.name} stays")
        return
    env = os.environ | {"GOOS": "wasip1", "GOARCH": "wasm", "GOTOOLCHAIN": "local",
                        "GOPROXY": "off", "GOWORK": "off", "GOFLAGS": ""}
    run(["go", "build", "-trimpath", "-buildvcs=false", "-buildmode=c-shared",
         "-ldflags=-s -w -buildid=", "-o", str(out), "."], cwd=src, env=env)
    run([sys.executable, str(examples.parent / "addmanifest.py"), str(out),
         str(src / f"{out.stem}.json")])

def leb(n):
    return bytes([n & 0x7f]) if n < 0x80 else bytes([n & 0x7f | 0x80]) + leb(n >> 7)

# A debug build, with its manifest, and its source map less the sources'
# text and where they were
def buildmoon(src, out):
    if not wanted(out):
        return
    elif not shutil.which("moon"):
        print(f"build.py: no moon, so {out.name} stays")
        return
    with tempfile.TemporaryDirectory() as tmp:
        run(["moon", "build", "--target", "wasm-gc", "--target-dir", tmp], cwd=src)
        built = pathlib.Path(tmp) / "wasm-gc" / "debug" / "build" / out.name
        body  = leb(8) + b"prospero" + (src / f"{out.stem}.json").read_bytes()
        out.write_bytes(built.read_bytes() + b"\0" + leb(len(body)) + body)
        m = json.loads(built.with_name(out.name + ".map").read_text(encoding="utf-8"))
    del m["sourcesContent"]
    for i, path in enumerate(m["sources"]):
        path = path.replace("\\", "/")
        core = path.find("/.moon/")
        m["sources"][i] = ("/home/me" + path[core:] if core>=0 else
                           f"/prospero/tests/plugins/{src.name}/{path.split('/')[-1]}")
    out.with_name(out.name + ".map").write_text(json.dumps(m, separators=(",", ":")))

for name in ["testplug", "testtool", "testagent", "testserve", "testnet"]:
    build(here / f"{name}.c", here / f"{name}.wasm")
    build(here / f"{name}.c", here / f"{name}64.wasm", target="wasm64")
build(here / "testskill.c", here / "testskill.wasm")
builddebug(here / "lines.c", here / "lines.wasm", "-O0", "-gdwarf-4")
builddebug(here / "lines.c", here / "lineso.wasm", "-O2", "-gdwarf-5")
builddebug(here / "lines.c", here / "lines64.wasm", "-O0", "-gdwarf-5", target="wasm64")
builddebug(here / "lines.c", here / "lineso64.wasm", "-O2", "-gdwarf-4", target="wasm64")
for name, dwarf, target in [("stops", 4, "wasm32"), ("stops64", 5, "wasm64")]:
    builddebug(here / "stops.c", here / f"{name}.wasm", "-O0", f"-gdwarf-{dwarf}",
               "-mtail-call", target=target)
for name, opt, dwarf, target in [("vars", "-O0", 4, "wasm32"), ("vars64", "-O0", 5, "wasm64"),
                                 ("varso", "-O2", 5, "wasm32"), ("varso64", "-O2", 4, "wasm64")]:
    builddebug(here / "vars.c", here / f"{name}.wasm", opt, f"-gdwarf-{dwarf}", target=target)
for name, dwarf, target in [("classes", 4, "wasm32"), ("classes64", 5, "wasm64")]:
    builddebug(here / "classes.cpp", here / f"{name}.wasm", "-O0", f"-gdwarf-{dwarf}",
               "-std=c++20", "-fno-exceptions", "-fno-rtti", target=target)
for name, opt, dwarf in [("inlines", "-O0", 4), ("inlineso", "-O2", 5)]:
    builddebug(here / "inlines.cpp", here / f"{name}.wasm", opt, f"-gdwarf-{dwarf}",
               "-std=c++20", "-fno-exceptions", "-fno-rtti", "-fno-builtin")
for name, opt, dwarf in [("ways", "-O0", 4), ("wayso", "-O2", 5)]:
    builddebug(here / "ways.c", here / f"{name}.wasm", opt, f"-gdwarf-{dwarf}")
for name, opt, dwarf in [("visits", "-O0", 4), ("visitsog", "-Og", 5), ("visitso", "-O2", 5)]:
    builddebug(here / "visits.c", here / f"{name}.wasm", opt, f"-gdwarf-{dwarf}")
builddebug(here / "serves.c", here / "serves.wasm", "-O0", "-gdwarf-4")
for name in ["returns", "zeroed"]:
    builddebug(here / f"{name}.c", here / f"{name}o.wasm", "-O2", "-gdwarf-5")
build(here / "imports.c", here / "imports.wasm", "-Wl,--export=imports")
build(here / "imports.c", here / "imports64.wasm", "-Wl,--export=imports", target="wasm64")
build(here / "testwasi.c", here / "testwasi.wasm")
build(here / "testfiles.c", here / "testfiles.wasm")
build(here / "testemsc.c", here / "testemsc.wasm")
build(examples / "nogrep.c", here / "nogrep.wasm")
build(examples / "audit.c", here / "audit.wasm")
build(examples / "brave.c", here / "brave.wasm")
build(examples / "github.c", here / "github.wasm")
build(examples / "outline.c", here / "outline.wasm")
build(examples / "ntfy.c", here / "ntfy.wasm")
build(examples / "watch.c", here / "watch.wasm")
build(examples / "checkpoint.c", here / "checkpoint.wasm")
build(examples / "inbox.c", here / "inbox.wasm")
build(examples / "mail.c", here / "mail.wasm")
for macro in ["UNSTABLE", "WASINAME", "ENV", "EMSCJS", "EMSCJMP", "MEMORY", "WRONGSIG", "UNKNOWN"]:
    build(here / "refused.c", here / f"refused-{macro.lower()}.wasm",
          f"-D{macro}=1", "-Wl,--export=prospero_on_tool_call",
          *(["-Wl,--import-memory"] if macro=="MEMORY" else []))
for macro in ["WRONGSIG64", "WASI64", "EMSC64", "PTR64"]:
    build(here / "refused.c", here / f"refused-{macro.lower()}.wasm",
          f"-D{macro}=1", "-Wl,--export=prospero_on_tool_call", target="wasm64")
buildlibc(here / "libc.c", here / "libc.wasm")
for name in ["deep", "gcbytes", "recimport", "refused-gcimm", "refused-gci16", "throws",
             "uncaught", "shapes"]:
    if wanted(here / f"{name}.wasm") and shutil.which("wasm-tools"):
        run(["wasm-tools", "parse", str(here / f"{name}.wat"), "-o", str(here / f"{name}.wasm")])
buildrust(here / "rust" / "lib.rs", here / "rust.wasm")
buildmoon(here / "moon", here / "moon.wasm")
buildgo(here / "go", here / "golang.wasm")
