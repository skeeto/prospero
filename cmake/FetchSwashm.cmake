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
  URL https://github.com/skeeto/swashm/releases/download/v0.1.0/swashm-0.1.0.tar.gz
  URL_HASH SHA256=3ef08bdea7b5a11a444a94485a7b279e6aa640d86d4fb125f7958bf1a9860a73
)
set(SWASHM_TESTS OFF CACHE INTERNAL "")
set(SWASHM_TOOLS OFF CACHE INTERNAL "")
set(SWASHM_WERROR OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(swashm)

# Never in an LTO build's link-time optimization: Swashm's unity build
# has its own Arena, Patch and the like, which GCC would compare with
# Prospero's of the same names (-Wodr). Across its C API there is
# nothing to inline anyway.
target_compile_options(swashm PRIVATE -fno-lto)
