#!/bin/sh
# Build the page for phones (cmake/PhonePage.cmake) as releases have it:
# in Emscripten's own Docker image, pinned by digest, with no network.
#
#   sh tools/phonepage.sh SRC OUT
#
# SRC is an unpacked source tarball (tools/dist.py), and OUT gets
# prospero-phone-VERSION.zip, which each program is then built with
# (-DPROSPERO_PHONE_ZIP), whatever its platform.
set -eu
image=emscripten/emsdk:7.0.5@sha256:b65cf3fb6a6737d45401458342164e1e5a1f20b5917bc4dc6c445bae6a0f10c1

if [ "$1" != --inside ]; then
    mkdir -p "$2"
    src=$(cd "$1" && pwd)
    out=$(cd "$2" && pwd)
    exec docker run --rm --network none -v "$src:/src:ro" -v "$out:/out" \
        --entrypoint sh "$image" /src/tools/phonepage.sh --inside "$(id -u):$(id -g)"
fi

emcmake cmake -S /src -B /tmp/page -DCMAKE_BUILD_TYPE=Release \
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build /tmp/page -j"$(nproc)"
cp /tmp/page/prospero-phone-*.zip /out/
chown "$2" /out/prospero-phone-*.zip
