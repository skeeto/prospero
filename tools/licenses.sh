#!/bin/sh
# Gather the licenses of what is linked into a release's Linux programs,
# for its LICENSES directory: this program's, the dependencies' from a
# source tarball's tree, and the C and C++ runtimes' from this system's
# packages, so run it where the programs were built (or alike).
#
#   tools/licenses.sh SRC OUT [gui [PHONEZIP]]
#
# SRC is an unpacked source tarball (tools/dist.py), with deps/. With
# gui, also the GUI's: SDL3, FreeType, Dear ImGui, md4c, the fonts, and
# gemma4.c's, from which the built-in model's code derives. With
# PHONEZIP, the page for phones that the program has inside
# (cmake/PhonePage.cmake), also those of what Emscripten linked into it,
# which are in there.
# A missing file is an error.
set -eu
src=$1
out=$2
gui=${3:-}
phone=${4:-}

mkdir -p "$out"
cp "$src/UNLICENSE" "$out/prospero.txt"
cp "$src/deps/mbedtls/LICENSE" "$out/mbedtls.txt"
cp "$src/deps/cpp-httplib/LICENSE" "$out/cpp-httplib.txt"
# Wuffs, a single file, carries its notice in a comment (Apache-2.0 OR MIT)
for f in "$src"/deps/wuffs/wuffs-*.c; do break; done
sed -n '/^\/\/ Copyright/,/^\/\/ SPDX-License-Identifier/s|^// \{0,1\}||p' "$f" \
    >"$out/wuffs.txt"
test -s "$out/wuffs.txt"
# ariel is public domain, but its Unicode tables derive from the Unicode
# Character Database, whose notice (Unicode License V3) its README quotes
{
    echo "ariel's Unicode tables derive from the Unicode Character Database:"
    echo
    sed -n '/^> UNICODE LICENSE V3$/,/^[^>]/s/^> \{0,1\}//p' "$src/deps/ariel/README.md"
} >"$out/unicode.txt"
grep -q '^UNICODE LICENSE V3$' "$out/unicode.txt"
# glibc, and GCC's runtime (its library exception), as Debian and
# Ubuntu record them
cp /usr/share/doc/libc6/copyright "$out/glibc.txt"
cp /usr/share/doc/libgcc-s1/copyright "$out/gcc-runtime.txt"

if [ "$gui" = gui ]; then
    cp "$src/deps/sdl3/LICENSE.txt" "$out/sdl3.txt"
    cat "$src/deps/freetype/LICENSE.TXT" "$src/deps/freetype/docs/FTL.TXT" \
        >"$out/freetype.txt"
    cp "$src/deps/imgui/LICENSE.txt" "$out/imgui.txt"
    cp "$src/deps/md4c/LICENSE.md" "$out/md4c.txt"
    cp "$src/assets/FONTS" "$out/fonts.txt"
    # The built-in model's code derives from gemma4.c (MIT), whose notice
    # ends gemma.cpp
    sed -n '/^\/\/ MIT License/,$s|^// \{0,1\}||p' "$src/src/gemma.cpp" \
        >"$out/gemma4.txt"
    test -s "$out/gemma4.txt"
fi

if [ -n "$phone" ]; then
    d=$(mktemp -d)
    (cd "$d" && cmake -E tar xf "$phone")
    cp "$d"/LICENSES/*.txt "$out/"
    rm -r "$d"
fi
