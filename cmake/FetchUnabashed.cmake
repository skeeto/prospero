# libunabashed, the from-scratch Bash 5.3 as a library, behind the
# "bash (builtin)" shell: `prospero --bash -c CMD` (bashhost). Pinned by
# its release tarball's URL and SHA256, or taken from deps/unabashed
# when present (FetchContentBundled.cmake).
#
#   unabashed  0.9.0 (UB_VERSION 0x000900)
#
# As a subproject it defines only the library: libunabashed, an object
# library (alias unabashed::unabashed) with unabashed.h on its include
# path, built with its own flags and the host's build type. Public
# domain.

include(FetchContent)
include(FetchContentBundled)

fetch_content_bundled(unabashed unabashed)
FetchContent_Declare(unabashed
  URL https://github.com/skeeto/unabashed/releases/download/v0.9.0/unabashed-0.9.0.tar.gz
  URL_HASH SHA256=aacc26749e7a1f3032672d1fcc9185e09b7aea3b25b0d270a9f7c10ed2001a07
)
FetchContent_MakeAvailable(unabashed)
