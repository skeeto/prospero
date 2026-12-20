#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Take KaTeX's fonts and tables for math.cpp: assets/katex/, src/mathdata.cpp.

  uv run tools/katex.py [--check] [--cache DIR]

Math (src/math.cpp) is laid out as KaTeX lays it out, in KaTeX's fonts,
from its npm package at the version and SHA-256 digest below:

- assets/katex/: fifteen of its twenty fonts (SIL OFL 1.1, whose
  Reserved Font Names forbid a modified copy the name, so they stay
  whole), copied unchanged. The five left out (Caligraphic-Bold,
  Fraktur-Bold, Main-BoldItalic, SansSerif-Bold, SansSerif-Italic) fall
  back on their regular forms.
- src/mathdata.cpp: each embedded font's character metrics, from
  src/fontMetricsData.js (depth, height, italic correction, skew and
  width, in ems), and the symbols of src/symbols.ts (a command or a
  character, in math or text mode: its class, font and code point),
  the macros of src/macros.ts named in MACROS, and the Unicode sub-
  and superscripts of src/unicodeSupOrSub.ts, under KaTeX's MIT license.

The output is deterministic. --check makes it in memory and compares it
with what is checked in, writing nothing.
"""

import argparse
import hashlib
import io
import json
import os
import re
import sys
import tarfile
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERSION = "0.16.47"
URL = f"https://registry.npmjs.org/katex/-/katex-{VERSION}.tgz"
SHA256 = "ad2d1ab2f7fcc227019784320e8a2c5218ff6bb333b36df4136d10365ae29375"

# The embedded fonts, in math.cpp's order (MF_*): its name, KaTeX's
FONTS = [
    ("MF_MAIN",   "Main-Regular"),
    ("MF_MAINB",  "Main-Bold"),
    ("MF_MAINI",  "Main-Italic"),
    ("MF_MATHI",  "Math-Italic"),
    ("MF_MATHBI", "Math-BoldItalic"),
    ("MF_AMS",    "AMS-Regular"),
    ("MF_CAL",    "Caligraphic-Regular"),
    ("MF_FRAK",   "Fraktur-Regular"),
    ("MF_SANS",   "SansSerif-Regular"),
    ("MF_SCRIPT", "Script-Regular"),
    ("MF_TT",     "Typewriter-Regular"),
    ("MF_SIZE1",  "Size1-Regular"),
    ("MF_SIZE2",  "Size2-Regular"),
    ("MF_SIZE3",  "Size3-Regular"),
    ("MF_SIZE4",  "Size4-Regular"),
]

GROUPS = {
    # symbols.ts's names for its groups, then math.cpp's
    "accent": "MG_ACCENT", "bin": "MG_BIN", "close": "MG_CLOSE",
    "inner": "MG_INNER", "mathord": "MG_MATHORD", "op": "MG_OP",
    "open": "MG_OPEN", "punct": "MG_PUNCT", "rel": "MG_REL",
    "spacing": "MG_SPACING", "textord": "MG_TEXTORD",
}


def fetch(cache):
    path = cache and os.path.join(cache, URL.rsplit("/", 1)[-1])
    if path and os.path.exists(path):
        with open(path, "rb") as fp:
            data = fp.read()
    else:
        with urllib.request.urlopen(URL) as r:
            data = r.read()
    got = hashlib.sha256(data).hexdigest()
    if got != SHA256:
        sys.exit(f"{URL}: SHA-256 {got}, expected {SHA256}")
    return tarfile.open(fileobj=io.BytesIO(data), mode="r:gz")


def member(tar, name):
    return tar.extractfile("package/" + name).read()


def jsstring(lit):
    """A JavaScript string literal's value: its quotes and escapes."""
    if lit == "null":
        return None
    body, r, i = lit[1:-1], "", 0
    simple = {"n": "\n", "t": "\t", "r": "\r", "b": "\b", "f": "\f",
              "v": "\v", "0": "\0"}
    while i < len(body):
        c = body[i]
        if c != "\\":
            r += c
            i += 1
            continue
        e = body[i+1]
        if e == "u":
            r += chr(int(body[i+2:i+6], 16))
            i += 6
        elif e == "x":
            r += chr(int(body[i+2:i+4], 16))
            i += 4
        else:
            r += simple.get(e, e)  # \\, \", \' and the others stand for themselves
            i += 2
    return r


def metrics(tar):
    """{font: {cp: [depth, height, italic, skew, width]}}, each value
    as KaTeX writes it."""
    src = member(tar, "src/fontMetricsData.js").decode()
    out = {}
    for m in re.finditer(r'"([A-Za-z0-9-]+)": \{(.*?)\n    \}', src, re.S):
        out[m.group(1)] = {
            int(cp): [v.strip() for v in vals.split(",")]
            for cp, vals in re.findall(r'"(\d+)": \[([^\]]*)\]', m.group(2))
        }
    return out


def symbols(tar):
    """[(mode, font, group, cp, name)] as symbols.ts defines them, its
    loops over letters and digits included; the wide characters (U+1D400
    on, math.cpp's mathwide) are left out."""
    src = member(tar, "src/symbols.ts").decode()
    lit = r'("(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\'|null)'
    pat = re.compile(r'defineSymbol\(\s*(math|text)\s*,\s*(main|ams)\s*,\s*'
                     r'([a-z]+)\s*,\s*' + lit + r'\s*,\s*' + lit +
                     r'\s*(?:,\s*(true|false))?\s*\);')
    out = []
    def define(mode, font, group, replace, name, unicode=False):
        cp = ord(replace) if replace else 0
        if replace and len(replace) != 1:
            sys.exit(f"symbols.ts: {name!r} replaced by {replace!r}")
        out.append((mode, font, group, cp, name))
        if unicode and replace:
            out.append((mode, font, group, cp, replace))
    for m in pat.finditer(src):
        mode, font, group, rep, name, uni = m.groups()
        define(mode, font, group, jsstring(rep), jsstring(name), uni == "true")
    # The loops at its end
    for ch in "0123456789/@.\"":
        define("math", "main", "textord", ch, ch)
    for ch in "0123456789!@*()-=+\";:?/.,":
        define("text", "main", "textord", ch, ch)
    for ch in "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz":
        define("math", "main", "mathord", ch, ch)
        define("text", "main", "textord", ch, ch)
    for ch in "\u00d0\u00de\u00fe":
        define("math", "main", "mathord", ch, ch)
        define("text", "main", "textord", ch, ch)
    if len(out) < 1000:
        sys.exit(f"symbols.ts: only {len(out)} symbols")
    return out


# The macros of src/macros.ts that math.cpp takes, by name; each is a
# plain string there, expanded as TeX by math.cpp's lexer
MACROS = """
~ \\bgroup \\egroup \\lq \\rq
\u212c \u2130 \u2131 \u210b \u2110 \u2112 \u2133 \u211b \u212d \u210c \u2128
\\llap \\rlap \\clap \\mathstrut \\underbar \\not \\neq \\ne \u2260
\\notin \u2209 \u27c2 \u203c \u220c \\vdots \u22ee
\\varGamma \\varDelta \\varTheta \\varLambda \\varXi \\varPi \\varSigma
\\varUpsilon \\varPhi \\varPsi \\varOmega \\substack \\colon \\boxed
\\iff \\implies \\impliedby \\dddot \\ddddot
\\dotsb \\dotsm \\dotsi \\dotsx \\DOTSI \\DOTSB \\DOTSX
\\tmspace \\, \\thinspace \\> \\: \\medspace \\; \\thickspace \\!
\\negthinspace \\negmedspace \\negthickspace \\enspace \\enskip \\quad
\\qquad \\tag \\tag@paren \\bmod \\pod \\pmod \\mod \\newline \\TeX
\\hspace \\@hspace \\@hspacer \\ordinarycolon \\vcentcolon \\dblcolon
\\coloneqq \\Coloneqq \\coloneq \\Coloneq \\eqqcolon \\Eqqcolon \\eqcolon
\\Eqcolon \\colonapprox \\Colonapprox \\colonsim \\Colonsim
\u2237 \u2239 \u2254 \u2255 \u2a74 \\ratio \\coloncolon \\colonequals
\\coloncolonequals \\equalscolon \\equalscoloncolon \\colonminus
\\coloncolonminus \\minuscolon \\minuscoloncolon \\coloncolonapprox
\\coloncolonsim \\notni \\limsup \\liminf \\injlim \\projlim
\\varlimsup \\varliminf \\varinjlim \\varprojlim \\imath \\jmath \\llbracket \\rrbracket
\u27e6 \u27e7 \\darr \\dArr \\Darr \\lang \\rang \\uarr \\uArr \\Uarr
\\N \\R \\Z \\alef \\alefsym \\Alpha \\Beta \\bull \\Chi \\clubs
\\cnums \\Complex \\Dagger \\diamonds \\empty \\Epsilon \\Eta \\exist
\\harr \\hArr \\Harr \\hearts \\image \\infin \\Iota \\isin \\Kappa
\\larr \\lArr \\Larr \\lrarr \\lrArr \\Lrarr \\Mu \\natnums \\Nu
\\Omicron \\plusmn \\rarr \\rArr \\Rarr \\real \\reals \\Reals \\Rho
\\sdot \\sect \\spades \\sub \\sube \\supe \\Tau \\thetasym \\weierp
\\Zeta \\argmin \\argmax \\plim \\bra \\ket \\braket \\Bra \\Ket
\\blue \\orange \\pink \\red \\green \\gray \\purple
""".split()


def macros(tar):
    """{name: body} of the plain-string macros in MACROS."""
    src = member(tar, "src/macros.ts").decode()
    lit = r'"(?:[^"\\\n]|\\.)*"'
    pat = re.compile(r'defineMacro\(\s*(' + lit + r')\s*,\s*((?:' + lit +
                     r'\s*\+?\s*)+)\);')
    out = {}
    for m in pat.finditer(src):
        name = jsstring(m.group(1))
        out[name] = "".join(jsstring(x) for x in re.findall(lit, m.group(2)))
    missing = [n for n in MACROS if n not in out]
    if missing:
        sys.exit(f"macros.ts: not plain strings: {missing}")
    return {n: out[n] for n in MACROS}


def scripts(tar):
    """[(cp, sub, base cp)] of src/unicodeSupOrSub.ts: a Unicode sub- or
    superscript character, typed in math, is a script of its base."""
    src = member(tar, "src/unicodeSupOrSub.ts").decode()
    subs = jsstring('"' + re.search(r"unicodeSubRegEx = /\^\[(.*?)\]/", src).group(1) + '"')
    lit = r"'(?:[^'\\]|\\.)*'"
    out = []
    for k, v in re.findall(r"(" + lit + r"): (" + lit + r")", src):
        k, v = jsstring(k), jsstring(v)
        out.append((ord(k), int(k in subs), ord(v)))
    if len(out) < 90:
        sys.exit(f"unicodeSupOrSub.ts: only {len(out)} characters")
    return sorted(out)


def cstr(s):
    """A C++ string literal of s's UTF-8 bytes."""
    r = '"'
    for b in s.encode():
        c = chr(b)
        if c in '"\\':
            r += "\\" + c
        elif 0x20 <= b < 0x7f:
            r += c
        else:
            r += f"\\x{b:02x}"
    r += '"'
    # A hex escape runs on into following hex digits: split the literal
    return re.sub(r'(\\x[0-9a-f]{2})(?=[0-9a-fA-F])', r'\1""', r)


def cnum(v):
    """KaTeX's number as a C++ float literal."""
    f = float(v)
    if f == 0:
        return "0"
    s = repr(f)
    return s + "f"


def generate(tar):
    lic = member(tar, "LICENSE").decode().strip().splitlines()
    met = metrics(tar)
    syms = symbols(tar)
    out = []
    w = out.append
    w("// KaTeX's font metrics and symbols, for math.cpp")
    w("//")
    w(f"// Generated by tools/katex.py from KaTeX {VERSION} (its")
    w("// src/fontMetricsData.js and src/symbols.ts): do not edit. The fonts are")
    w("// in assets/katex/, embedded by fonts.cpp in the order of MF_*.")
    w("//")
    for line in lic:
        w(("// " + line).rstrip())
    w("")
    w("enum : i32 {")
    names = [f[0] for f in FONTS]
    for i in range(0, len(names), 6):
        w("    " + ", ".join(names[i:i+6]) + ",")
    w("    MF_N")
    w("};")
    w("")
    w("// KaTeX's names, as fontMetricsData.js keys them")
    w("static Str const mathfontnames[] = {")
    for _, k in FONTS:
        w(f'    "{k}",')
    w("};")
    w("")
    w("// A character's box in its font, in ems: depth below the baseline,")
    w("// height above, italic correction, skew (for accents) and width")
    w("struct MathMetric { i32 cp; f32 depth, height, italic, skew, width; };")
    w("")
    w("// Sorted by font, then code point; mathmetricfont[f] to [f+1] is f's")
    w("static MathMetric const mathmetrics[] = {")
    starts = []
    n = 0
    for _, k in FONTS:
        starts.append(n)
        for cp in sorted(met[k]):
            d, h, ic, sk, wd = met[k][cp]
            w(f"    {{0x{cp:04x}, {cnum(d)}, {cnum(h)}, {cnum(ic)}, {cnum(sk)}, {cnum(wd)}}},")
            n += 1
    w("};")
    starts.append(n)
    w("static i32 const mathmetricfont[] = {")
    for i in range(0, len(starts), 8):
        w("    " + ", ".join(str(s) for s in starts[i:i+8]) + ",")
    w("};")
    w("")
    w("// What a symbol's atom is (symbols.ts's groups)")
    w("enum : u8 {")
    gs = sorted(set(GROUPS.values()))
    w("    " + ", ".join(gs[:6]) + ",")
    w("    " + ", ".join(gs[6:]))
    w("};")
    w("")
    w("struct MathSym { Str name; u8 group; u8 ams; i32 cp; };")
    w("")
    for mode in ("math", "text"):
        rows = {}
        for m, font, group, cp, name in syms:
            if m == mode:
                rows[name] = (font, group, cp)  # a later definition wins
        w(f"// {mode.capitalize()} mode's symbols: a command or a character, by its")
        w("// UTF-8 bytes, sorted; its group, whether it is in AMS-Regular (else")
        w("// in Main-Regular, or a letter's own font), and its code point")
        w(f"static MathSym const mathsyms{mode}[] = {{")
        for name in sorted(rows, key=lambda s: s.encode()):
            font, group, cp = rows[name]
            w(f"    {{{cstr(name)}, {GROUPS[group]}, {int(font == 'ams')}, 0x{cp:04x}}},")
        w("};")
        w("")
    w("// Macros from src/macros.ts: a command or a character, by its UTF-8")
    w("// bytes, sorted, and the TeX it expands to (#1 for its argument)")
    w("struct MathMacro { Str name; Str body; };")
    w("")
    w("static MathMacro const mathmacros[] = {")
    mac = macros(tar)
    for name in sorted(mac, key=lambda s: s.encode()):
        w(f"    {{{cstr(name)}, {cstr(mac[name])}}},")
    w("};")
    w("")
    w("// Unicode's sub- and superscript characters (src/unicodeSupOrSub.ts),")
    w("// sorted: each is a script of the character it stands for")
    w("struct MathScript { i32 cp; b32 sub; i32 base; };")
    w("")
    w("static MathScript const mathscripts[] = {")
    for cp, sub, base in scripts(tar):
        w(f"    {{0x{cp:04x}, {sub}, 0x{base:04x}}},")
    w("};")
    return "\n".join(out).rstrip() + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true",
                    help="compare with what is checked in, writing nothing")
    ap.add_argument("--cache", metavar="DIR",
                    help=f"take {URL.rsplit('/', 1)[-1]} from DIR if it is there")
    args = ap.parse_args()
    tar = fetch(args.cache)
    files = {}
    for _, k in FONTS:
        name = f"KaTeX_{k}.ttf"
        files[os.path.join("assets", "katex", name)] = member(tar, "dist/fonts/" + name)
    files[os.path.join("src", "mathdata.cpp")] = generate(tar).encode()
    bad = 0
    for rel, data in files.items():
        path = os.path.join(ROOT, rel)
        digest = hashlib.sha256(data).hexdigest()
        if args.check:
            try:
                with open(path, "rb") as fp:
                    same = fp.read() == data
            except OSError:
                same = False
            print(f"{rel}: {'ok' if same else 'DIFFERS'} {digest}")
            bad |= not same
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as fp:
                fp.write(data)
            print(f"{rel}: {len(data)} bytes, SHA-256 {digest}")
    return bad


if __name__ == "__main__":
    sys.exit(main())
