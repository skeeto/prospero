# Swashm, the WebAssembly interpreter that runs plugins (src/plugin.cpp),
# pinned by URL and SHA256, or taken from deps/swashm when present
# (FetchContentBundled.cmake).
#
#   swashm  a commit of github.com/skeeto/swashm, until its first release
#
# Target: swashm, Swashm's own static library of its unity build, with
# its own flags (-ffp-contract=off -fno-math-errno, Wasm's float rules),
# which references no C++ runtime and no libm. Its header, swashm.h, is
# on the include path of what links it. Public domain (UNLICENSE).

include(FetchContent)
include(FetchContentBundled)

fetch_content_bundled(swashm swashm)
FetchContent_Declare(swashm
  URL https://github.com/skeeto/swashm/archive/1fd4528b7f83ca0cd8c4cf251595af79312650e9.tar.gz
  URL_HASH SHA256=edcf11752a9343e794525cd42f15f9cf28950d3c6e94f51c1662e39f8bf2425d
)
set(SWASHM_TESTS OFF CACHE INTERNAL "")
set(SWASHM_TOOLS OFF CACHE INTERNAL "")
set(SWASHM_WERROR OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(swashm)
