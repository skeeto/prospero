# /// script
# requires-python = ">=3.10"
# ///
"""Put a manifest in a built plugin, for a toolchain that can't place a
custom section itself (Go's): appends a "prospero" custom section of the
JSON file's bytes to the module, in place, replacing any it had.

    $ uv run addmanifest.py myplug.wasm myplug.json
"""
import json
import sys


def leb(n):
    out = bytearray()
    while True:
        b, n = n & 0x7f, n >> 7
        out.append(b | (0x80 if n else 0))
        if not n:
            return bytes(out)


def readleb(data, at):
    n = shift = 0
    while True:
        b = data[at]
        at += 1
        n |= (b & 0x7f) << shift
        shift += 7
        if not b & 0x80:
            return n, at


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__.strip())
    path, manifest = sys.argv[1:]
    with open(manifest, "rb") as f:
        text = f.read()
    try:
        json.loads(text)  # one that isn't JSON would only be ignored
    except ValueError as e:
        sys.exit(f"addmanifest: {manifest}: not JSON: {e}")
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\0asm\1\0\0\0":
        sys.exit(f"addmanifest: {path}: not a WebAssembly module")

    # Its sections, but a "prospero" one
    out, at = bytearray(data[:8]), 8
    while at < len(data):
        sid = data[at]
        size, body = readleb(data, at + 1)
        end = body + size
        if sid == 0:
            nlen, name = readleb(data, body)
            if data[name:name+nlen] == b"prospero":
                at = end
                continue
        out += data[at:end]
        at = end

    name = b"prospero"
    section = leb(len(name)) + name + text
    out += b"\0" + leb(len(section)) + section
    with open(path, "wb") as f:
        f.write(out)


if __name__ == "__main__":
    main()
