#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.9"
# dependencies = []
# ///
"""Pack the page for mobile devices, for its build (cmake/PhonePage.cmake).

  tools/phonezip.py OUT.zip [NAME=]FILE ...

Each FILE goes into OUT.zip as page/NAME, NAME being its own if not
given. The server hands them out as they are packed here, so deflated
as well as zlib does it (src/phoneweb.cpp). A NAME with a slash stays
out of page/, and so of what is handed out: LICENSES/X.txt is for the
releases (tools/licenses.sh). Sorted, with fixed times and modes, so that
the same files make the same zip.

A page has a version, by the bytes of all its files: index.html gets it
as its meta element of that name, and the server finds it beside page/,
in version. So a page that the browser kept knows that it is an old one.
"""

import hashlib
import os
import sys
import zipfile

VERSION = b'<meta name="version" content="">'


def main(out, *args):
    files = {}
    for arg in args:
        name, sep, path = arg.partition("=")
        if not sep:
            name, path = os.path.basename(arg), arg
        with open(path, "rb") as f:
            files[name if "/" in name else f"page/{name}"] = f.read()
    sums = [f"{name} {hashlib.sha256(data).hexdigest()}\n"
            for name, data in sorted(files.items()) if name.startswith("page/")]
    version = hashlib.sha256("".join(sums).encode()).hexdigest()[:16].encode()
    index = files["page/index.html"]
    if index.count(VERSION) != 1:
        sys.exit(f"index.html needs one {VERSION.decode()}")
    files["page/index.html"] = index.replace(VERSION, VERSION.replace(b'""', b'"%s"' % version))
    files["version"] = version
    with zipfile.ZipFile(out + ".tmp", "w") as z:
        for name, data in sorted(files.items()):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.create_system = 3  # Unix, for the mode bits
            info.external_attr = 0o100644 << 16
            how = zipfile.ZIP_STORED if name == "version" else zipfile.ZIP_DEFLATED
            z.writestr(info, data, how, 9)
    os.replace(out + ".tmp", out)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
