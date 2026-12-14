#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""The release notes: Help's What's New page, and tag messages from it.

  uv run tools/news.py tag VERSION     print vVERSION's tag message
  uv run tools/news.py seed            write the page from the v* tags

assets/help/14-news.md is where release notes are written: one section
per release, newest first, headed "## VERSION (YYYY-MM-DD)", its
bullets as the tag message has them, issues as links,
[#147](https://github.com/skeeto/prospero/issues/147). A release adds
its section in the version bump's commit, then tags from it:

  uv run tools/news.py tag 0.26.0 | git tag -s -F - v0.26.0

The message is "Release VERSION", a blank line, and the section's body,
its issue links back to plain #N.

seed rebuilt the page from the tags once, when the page began; it is
kept for a page that must be made again.
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PAGE = ROOT / "assets" / "help" / "14-news.md"
ISSUES = "https://github.com/skeeto/prospero/issues/"

HEAD = """\
# What's New

Each release of Prospero, newest first, with the date it was tagged.
Numbers such as #147 are issues on GitHub. The version running is in
Help → About Prospero.
"""


def linkissues(text):
    return re.sub(r"(?<![\[\w])#(\d+)\b", rf"[#\1]({ISSUES}\1)", text)


def unlinkissues(text):
    return re.sub(r"\[#(\d+)\]\(" + re.escape(ISSUES) + r"\d+\)", r"#\1", text)


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], check=True,
                          capture_output=True, text=True).stdout


def seed():
    sep = "\x1e"
    out = git("for-each-ref", "--sort=-creatordate",
              f"--format=%(refname:short) %(creatordate:short)%0a%(contents){sep}",
              "refs/tags/v*")
    parts = [HEAD]
    for rec in out.split(sep):
        rec = rec.strip("\n")
        if not rec:
            continue
        first, _, msg = rec.partition("\n")
        name, date = first.split()
        msg = msg.split("-----BEGIN PGP SIGNATURE-----")[0]
        lines = msg.strip("\n").split("\n")
        if lines and lines[0].startswith("Release "):
            lines = lines[1:]
        body = "\n".join(lines).strip("\n")
        parts.append(f"## {name[1:]} ({date})\n\n{linkissues(body)}\n")
    PAGE.write_text("\n".join(parts), newline="\n")


def tag(version):
    text = PAGE.read_text()
    m = re.search(rf"^## {re.escape(version)} \(\d{{4}}-\d\d-\d\d\)\n(.*?)(?=^## |\Z)",
                  text, re.M | re.S)
    if not m:
        sys.exit(f"news.py: no section for {version} in {PAGE.name}")
    body = unlinkissues(m.group(1)).strip("\n")
    sys.stdout.write(f"Release {version}\n\n{body}\n")


def main():
    if sys.argv[1:] == ["seed"]:
        seed()
    elif len(sys.argv) == 3 and sys.argv[1] == "tag":
        tag(sys.argv[2])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
