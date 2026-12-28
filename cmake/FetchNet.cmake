# The POSIX HTTP stack: cpp-httplib (header-only) over mbedTLS, as the
# `httpnet` INTERFACE target. Windows uses WinHTTP instead, so this is
# included only on POSIX. Patterns from elfeed2's FetchTLS.cmake and
# FetchCppHttplib.cmake, without zlib: the harness never asks for
# compressed responses (WinHTTP doesn't either), and gzip would only
# delay streamed tokens.
#
# mbedTLS 3.6 is the LTS line. Its TLS 1.3 support needs PSA crypto,
# which the edge initializes itself with psa_crypto_init(), and whose one
# store of keys every connection shares. Each request has a thread and a
# connection of its own, so the store must be locked, which mbedTLS leaves
# out by default (distributions' packages have it): two handshakes at once
# could fail, or corrupt the heap. The definitions are PUBLIC, as contexts
# that the edge makes are laid out by them too. With
# PROSPERO_DEPS=LOCAL it is the system's, 3.6 but not 4.0, which moved
# PSA crypto into TF-PSA-Crypto and dropped APIs the edge calls.
# cpp-httplib is fetched either way: its mbedTLS backend is newer than
# some distributions' cpp-httplib (Ubuntu 26.04's 0.26).

include(FetchContent)
include(FetchContentBundled)

if(PROSPERO_DEPS STREQUAL "FETCH")
  fetch_content_bundled(mbedtls mbedtls)
  set(ENABLE_PROGRAMS        OFF CACHE BOOL "" FORCE)
  set(ENABLE_TESTING         OFF CACHE BOOL "" FORCE)
  set(MBEDTLS_AS_SUBPROJECT  ON  CACHE BOOL "" FORCE)
  set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    mbedtls
    URL      https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.7/mbedtls-3.6.7.tar.bz2
    URL_HASH SHA256=a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6
  )
  FetchContent_MakeAvailable(mbedtls)
  target_compile_definitions(mbedcrypto PUBLIC
    MBEDTLS_THREADING_C MBEDTLS_THREADING_PTHREAD)
  set(prospero_mbedtls mbedtls mbedx509 mbedcrypto)
else()
  find_package(MbedTLS 3.6 REQUIRED CONFIG)
  if(MbedTLS_VERSION VERSION_GREATER_EQUAL 4)
    message(FATAL_ERROR "mbedTLS ${MbedTLS_VERSION} is too new: Prospero needs 3.6")
  endif()
  message(STATUS "mbedtls: system ${MbedTLS_VERSION}")
  set(prospero_mbedtls MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto)
endif()

# SOURCE_SUBDIR names a missing directory so that only the sources are
# populated: cpp-httplib's own CMakeLists would look for OpenSSL.
fetch_content_bundled(cpp-httplib cpp-httplib)
FetchContent_Declare(
  cpp-httplib
  URL           https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.73.0.tar.gz
  URL_HASH      SHA256=edb729bc92a6df6ccc803fca25177a051cc3263397a8e234d12ca1520651da69
  SOURCE_SUBDIR _no_cmake_
)
FetchContent_MakeAvailable(cpp-httplib)

# A copy of the builder's own may be an older one, which the edge compiles
# with, only to lose responses and hang on cancels.
file(STRINGS "${cpp-httplib_SOURCE_DIR}/httplib.h" prospero_httplib
  REGEX "^#define CPPHTTPLIB_VERSION \"" LIMIT_COUNT 1)
string(REGEX REPLACE ".*\"([^\"]*)\".*" "\\1" prospero_httplib "${prospero_httplib}")
if(prospero_httplib VERSION_LESS 0.73)
  message(FATAL_ERROR "cpp-httplib ${prospero_httplib} is too old: Prospero needs 0.73. "
    "It is in ${cpp-httplib_SOURCE_DIR}. Without deps/cpp-httplib and "
    "FETCHCONTENT_SOURCE_DIR_CPP-HTTPLIB, the right one is downloaded.")
endif()

if(NOT TARGET httpnet)
  add_library(httpnet INTERFACE)
  target_include_directories(httpnet SYSTEM INTERFACE "${cpp-httplib_SOURCE_DIR}")
  target_link_libraries(httpnet INTERFACE ${prospero_mbedtls})
  # On macOS, mbedTLS's roots come from /etc/ssl/cert.pem, Apple's
  # anchors alone, rather than the keychain, but the system decides on
  # each chain (http_httplib.cpp). Security and CoreFoundation are loaded
  # then, not linked: linking them costs every process start about a
  # millisecond, and every tool process starts under a reaper that is
  # this executable.
  target_compile_definitions(httpnet INTERFACE
    CPPHTTPLIB_MBEDTLS_SUPPORT CPPHTTPLIB_NO_EXCEPTIONS
    CPPHTTPLIB_DISABLE_MACOSX_AUTOMATIC_ROOT_CERTIFICATES)
endif()
