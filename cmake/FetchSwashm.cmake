# Swashm, the WebAssembly interpreter that runs plugins (src/plugin.cpp),
# pinned by URL and SHA256, or taken from deps/swashm when present
# (FetchContentBundled.cmake).
#
#   swashm  a release of github.com/skeeto/swashm, its source tarball
#
# Target: swashm, Swashm's own static library of its unity build, with
# its own flags (-ffp-contract=off -fno-math-errno, Wasm's float rules),
# which references no C++ runtime and no libm. Its header, swashm.h, is
# on the include path of what links it. Public domain (UNLICENSE).

include(FetchContent)
include(FetchContentBundled)

fetch_content_bundled(swashm swashm)
FetchContent_Declare(swashm
  URL https://github.com/skeeto/swashm/releases/download/v0.1.1/swashm-0.1.1.tar.gz
  URL_HASH SHA256=0955edf6b8e102e6acd8790e45df553136b7665cd1199a45e87e8e7628aacabe
)
set(SWASHM_TESTS OFF CACHE INTERNAL "")
set(SWASHM_TOOLS OFF CACHE INTERNAL "")
set(SWASHM_WERROR OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(swashm)

