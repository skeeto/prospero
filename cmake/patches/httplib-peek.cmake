# Two faults of cpp-httplib 0.43 over mbedTLS, with its own fixes:
#
# - It looks whether the server hung up, before each write and once a
#   request is out, by reading a byte, and it dropped that byte. If the
#   response had begun to come by then, from a server nearby or one that
#   answers before it has read the whole request (a 413), it lost its first
#   byte, and the request failed: "Failed to read connection". The byte is
#   kept for the next read now (its commit 2fa0417, in 0.51).
# - A response with neither a length nor chunks ends as the server closes.
#   That was taken for a failure to read, and the whole response dropped,
#   whether the server told so first, as TLS has it (close_notify), or just
#   hung up. Both are an end now (as in 0.44), as over plain http.
#
# A version that has one is left as it is there, and one where the
# functions are not found as they were fails the configure. The patched
# header is a copy, in the build tree, as a bundled deps/cpp-httplib may be
# read-only (the container builds mount it so).
#
#   cmake -DSRC=<cpp-httplib source dir> -DDST=<dir> -P httplib-peek.cmake

cmake_policy(VERSION 3.25)

file(READ "${SRC}/httplib.h" text)

function(swap old new)
  string(FIND "${text}" "${old}" first)
  string(FIND "${text}" "${old}" last REVERSE)
  if(first EQUAL -1 OR NOT first EQUAL last)
    message(FATAL_ERROR "${SRC}/httplib.h: the mbedTLS backend is not as in "
      "cpp-httplib 0.43: update cmake/patches/httplib-peek.cmake. Not found once:\n${old}")
  endif()
  string(REPLACE "${old}" "${new}" text "${text}")
  set(text "${text}" PARENT_SCOPE)
endfunction()

if(NOT text MATCHES "has_peeked_byte")
  swap([==[
  MbedTlsSession() { mbedtls_ssl_init(&ssl); }
]==] [==[
  // PROSPERO_PATCHED: a byte that is_peer_closed() read, for the next read()
  unsigned char peeked_byte = 0;
  bool has_peeked_byte = false;

  MbedTlsSession() { mbedtls_ssl_init(&ssl); }
]==])

  swap([==[
  auto msession = static_cast<impl::MbedTlsSession *>(session);
  int ret =
      mbedtls_ssl_read(&msession->ssl, static_cast<unsigned char *>(buf), len);
]==] [==[
  auto msession = static_cast<impl::MbedTlsSession *>(session);

  // Serve a byte consumed by the is_peer_closed() probe before reading more.
  if (msession->has_peeked_byte) {
    if (len == 0) { return 0; }
    auto p = static_cast<unsigned char *>(buf);
    p[0] = msession->peeked_byte;
    msession->has_peeked_byte = false;
    size_t n = 1;
    // Top up with any already-decrypted bytes without risking a block.
    if (len > 1 && mbedtls_ssl_get_bytes_avail(&msession->ssl) > 0) {
      int extra = mbedtls_ssl_read(&msession->ssl, p + 1, len - 1);
      if (extra > 0) { n += static_cast<size_t>(extra); }
    }
    err.code = ErrorCode::Success;
    return static_cast<ssize_t>(n);
  }

  int ret =
      mbedtls_ssl_read(&msession->ssl, static_cast<unsigned char *>(buf), len);
]==])

  swap([==[
  return static_cast<int>(mbedtls_ssl_get_bytes_avail(&msession->ssl));
]==] [==[
  return static_cast<int>(mbedtls_ssl_get_bytes_avail(&msession->ssl)) +
         (msession->has_peeked_byte ? 1 : 0);
]==])

  swap([==[
  if (mbedtls_ssl_get_bytes_avail(&msession->ssl) > 0) { return false; }
]==] [==[
  if (msession->has_peeked_byte ||
      mbedtls_ssl_get_bytes_avail(&msession->ssl) > 0) {
    return false;
  }
]==])

  swap([==[
  // Try a 1-byte read to check connection status
  // Note: This will consume the byte if data is available, but for the
  // purpose of checking if peer is closed, this should be acceptable
  // since we're only called when we expect the connection might be closing
  unsigned char buf;
  int ret = mbedtls_ssl_read(&msession->ssl, &buf, 1);

  // If we got data or WANT_READ (would block), connection is alive
  if (ret > 0 || ret == MBEDTLS_ERR_SSL_WANT_READ) { return false; }
]==] [==[
  // Probe with a 1-byte read (Mbed TLS has no peek API). If the probe lands
  // on application data, e.g. a response that already arrived, push the
  // byte back so the next read() delivers it instead of losing it.
  unsigned char buf;
  int ret = mbedtls_ssl_read(&msession->ssl, &buf, 1);

  // If we got data or WANT_READ (would block), connection is alive
  if (ret > 0) {
    msession->peeked_byte = buf;
    msession->has_peeked_byte = true;
    return false;
  }
  if (ret == MBEDTLS_ERR_SSL_WANT_READ) { return false; }
]==])
endif()

if(NOT text MATCHES "err.code == ErrorCode::PeerClosed[)] { return 0; }")
  swap([==[
  impl::mbedtls_last_error() = ret;
  return -1;
}

inline ssize_t write(session_t session, const void *buf, size_t len,
]==] [==[
  impl::mbedtls_last_error() = ret;
  // PROSPERO_PATCHED: the server's notice that it closes ends the data
  if (err.code == ErrorCode::PeerClosed) { return 0; }
  return -1;
}

inline ssize_t write(session_t session, const void *buf, size_t len,
]==])
endif()

# Written only when it changes, so that a configure rebuilds nothing
set(was)
if(EXISTS "${DST}/httplib.h")
  file(READ "${DST}/httplib.h" was)
endif()
if(NOT "${was}" STREQUAL "${text}")
  file(WRITE "${DST}/httplib.h" "${text}")
endif()
