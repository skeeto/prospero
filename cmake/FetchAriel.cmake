# ariel, the terminal emulation library, pinned by URL and SHA256, or
# taken from deps/ariel when present (FetchContentBundled.cmake).
#
#   ariel  a release of github.com/skeeto/ariel, its source tarball
#
# Target: ariel, an object library of ariel.c with its own flags (C11),
# whose header, ariel.h, is on the include path of what links it. Its
# tests (ariel_unit, ariel_fuzz) run in this ctest, where the build can
# run what it builds; its tools stay off. Public domain (UNLICENSE),
# with Unicode tables under the Unicode License V3 (its README).

include(FetchContent)
include(FetchContentBundled)

fetch_content_bundled(ariel ariel)
FetchContent_Declare(ariel
  URL https://github.com/skeeto/ariel/releases/download/v1.0.0/ariel-1.0.0.tar.gz
  URL_HASH SHA256=2379e08e4d8c332784db8d9c114eab47377701debf4e0908785f3b756e5c01eb
)
if(NOT CMAKE_CROSSCOMPILING OR PROSPERO_CROSS_TESTS)
  set(ARIEL_TESTS ON CACHE INTERNAL "")
else()
  set(ARIEL_TESTS OFF CACHE INTERNAL "")
endif()
set(ARIEL_TOOLS OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(ariel)
