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
  URL https://github.com/skeeto/swashm/releases/download/v0.2.0/swashm-0.2.0.tar.gz
  URL_HASH SHA256=37da131e3f28eae1b95334bf395c115d0cb42690890828d24177c0b916b56e34
)
set(SWASHM_TESTS OFF CACHE INTERNAL "")
set(SWASHM_TOOLS OFF CACHE INTERNAL "")
set(SWASHM_WERROR OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(swashm)

