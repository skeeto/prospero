// POSIX HTTP edge: cpp-httplib over mbedTLS, behind a C interface
//
// The one translation unit in the POSIX build that uses the C++ standard
// library. main_posix.cpp runs each request on its own thread through
// httpedge_run and may cancel it from any other thread. Built without
// exceptions (CPPHTTPLIB_NO_EXCEPTIONS), and never retries.
//
// The client would, though: over TLS it sends a request again, over a new
// connection, if the server has hung up by the time it is out, though the
// server may have read it all, and acted on it. So once a connection has
// shaken hands, any other is stopped as it begins.
//
// Cancellation must return promptly. It latches a flag and calls the
// client's stop(), which is for other threads to call: it shuts down the
// connection, and what is still connecting or shaking hands, to
// whichever of the host's addresses, gives up within 100 ms. Only a stop
// before the client has begun is lost, so the callback for each new
// socket looks at the flag, and repeats it.
//
// The stop waits on a mutex, though, which the client holds as it says
// goodbye to the server, and that takes minutes if the server stopped
// reading in the middle of a body. So a duplicate of the socket is kept
// once a body goes out, and shut down first. The duplicate shares the
// connection but not the descriptor number, so a shutdown can never land
// on an unrelated descriptor that reused the number after the client
// closed its own.
//
// On macOS the system decides whether to trust a server's chain, as it
// does for Safari, so that roots a user or an administrator added (a
// corporate proxy's) are trusted, and roots they distrusted are not:
// mbedTLS's own verdict, against /etc/ssl/cert.pem, holds Apple's roots
// alone. The host name is checked here as well as by the system.
// main_edgetest.cpp tests this through calls of its own (EDGE_TEST).
// Elsewhere mbedTLS decides.
//
// It also does TLS for the connections of main_posix.cpp (os_net), which
// owns their sockets and does the waiting: tlsedge_*, at the end. Whom to
// trust is decided by the same steps as for https.
//
// This is free and unencumbered software released into the public domain.
#define CPPHTTPLIB_EXPECT_100_THRESHOLD 0  // never wait for "100 Continue"
#include <httplib.h>
#include <psa/crypto.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <mutex>
#include <stddef.h>
#ifdef __APPLE__
#  include <dlfcn.h>
#endif

#ifndef MBEDTLS_THREADING_C
#  error "requests on several threads need an mbedTLS with MBEDTLS_THREADING_C"
#endif

// Shared with main_posix.cpp, which declares the same layout.
extern "C" {
struct HttpEdgeReq {
    char const *origin;     // "scheme://host:port", null-terminated
    char const *path;       // with any query, null-terminated
    char const *method;     // null-terminated
    char const *headers;    // "Name: value\r\n" lines
    ptrdiff_t   headerslen;
    char const *body;
    ptrdiff_t   bodylen;
    int         connectms;
    int         readms;     // 0: no limit
    void       *ctx;
    int       (*head)(void *ctx, int status, char const *hdrs, ptrdiff_t len);
    int       (*data)(void *ctx, char const *buf, ptrdiff_t len);
    char       *err;        // receives a description, null-terminated
    ptrdiff_t   errcap;
};
}

enum {
    EDGE_OK,
    EDGE_CANCEL,   // httpedge_cancel was called
    EDGE_CONNECT,  // could not connect
    EDGE_IO,       // the connection failed after connecting
    EDGE_ABORT,    // a callback returned 0
    EDGE_TRUST,    // the server's certificate was refused
};

// What is known of a server's certificate, for one handshake
struct EdgeTrust {
    std::string host;               // whom it is to be for
    std::string untrusted;          // why it was refused, if it was
    bool        trusted   = false;  // the system took it (macOS),
    long        overruled = 0;      // whatever mbedTLS had against it
};

struct Edge {
    std::mutex       mu;
    bool             cancelled = false;
    httplib::Client *cli       = nullptr;  // while it has a request
    int              dupfd     = -1;       // its socket, once a body goes out

    // The request's thread only
    bool      met   = false;  // a connection has shaken hands,
    bool      again = false;  // and the client began another
    EdgeTrust trust;
};

// Store msg, null-terminated, cut short at a character boundary if need be.
static void edgetell(char *err, ptrdiff_t cap, std::string const &msg)
{
    if (cap > 0) {
        size_t n = msg.size() < (size_t)cap-1 ? msg.size() : (size_t)cap-1;
        for (; n<msg.size() && n && (msg[n]&0xc0)==0x80; n--) {}
        memcpy(err, msg.data(), n);
        err[n] = 0;
    }
}

static void edgeerr(HttpEdgeReq *r, std::string const &msg)
{
    edgetell(r->err, r->errcap, msg);
}

static void edgeinit()
{
    static std::once_flag once;
    std::call_once(once, [] {
        psa_crypto_init();
        mbedtls_ssl_list_ciphersuites();  // makes a static list, without a lock
    });
}

// The first of the problems that mbedTLS lists, one to a line.
static std::string edgeproblem(char const *list)
{
    std::string why = list ? list : "";
    size_t      eol = why.find('\n');
    why = why.substr(0, eol);
    while (!why.empty() && why.back()==' ') {
        why.pop_back();
    }
    return why.empty() ? "it does not verify" : why;
}

// mbedTLS's own verdict on each certificate of the chain, against the
// system's roots: any problem refuses it, and the first is kept as the
// reason.
static bool edgepreverify(EdgeTrust *e, httplib::tls::VerifyContext const &v)
{
    if (!v.preverify_ok && e->untrusted.empty()) {
        e->untrusted = edgeproblem(v.error_string);
    }
    return v.preverify_ok;
}

// mbedTLS decides whom a client trusts.
static void edgembedtls(httplib::Client *cli, Edge *e)
{
    cli->set_server_certificate_verifier([e](httplib::tls::VerifyContext const &v) {
        return edgepreverify(&e->trust, v);
    });
    cli->set_session_verifier([e](httplib::tls::session_t) {
        e->met = true;
        return httplib::SSLVerifierResponse::NoDecisionMade;  // as without
    });
}


#ifdef __APPLE__
// The system's trust evaluation (Security.framework), declared by hand,
// and loaded at the first https request rather than linked: every tool
// process starts under a reaper that is this executable, and the two
// frameworks would cost each one about a millisecond.
using CFRef = void const *;  // any CoreFoundation or Security object

enum : unsigned {
    CF_UTF8 = 0x08000100,  // kCFStringEncodingUTF8
};

struct EdgeSec {
    CFRef         (*datanew)(CFRef, unsigned char const *, long);
    CFRef         (*arraynew)(CFRef, CFRef *, long, void const *);
    CFRef         (*strnew)(CFRef, unsigned char const *, long, unsigned, unsigned char);
    unsigned char (*strget)(CFRef, char *, long, unsigned);
    CFRef         (*errdesc)(CFRef);
    void          (*release)(CFRef);
    CFRef         (*certnew)(CFRef, CFRef);
    CFRef         (*sslpolicy)(unsigned char, CFRef);
    int           (*trustnew)(CFRef, CFRef, CFRef *);
    int           (*setanchors)(CFRef, CFRef);
    bool          (*evaluate)(CFRef, CFRef *);
    void const     *arraycb;  // &kCFTypeArrayCallBacks
};

static CFRef edgeanchors;  // tests only: in place of the system's

// The frameworks, loaded once, or null if they cannot be, which leaves
// the chain to mbedTLS.
static EdgeSec *edgesec()
{
    static EdgeSec        s;
    static bool           ok;
    static std::once_flag once;
    std::call_once(once, [] {
        int   flags = RTLD_NOW | RTLD_LOCAL;
        void *cf    = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", flags);
        void *sec   = dlopen("/System/Library/Frameworks/Security.framework/Security", flags);
        if (!cf || !sec) {
            return;
        }
        s.datanew    = (CFRef (*)(CFRef, unsigned char const *, long))dlsym(cf, "CFDataCreate");
        s.arraynew   = (CFRef (*)(CFRef, CFRef *, long, void const *))dlsym(cf, "CFArrayCreate");
        s.strnew     = (CFRef (*)(CFRef, unsigned char const *, long, unsigned,
                                  unsigned char))dlsym(cf, "CFStringCreateWithBytes");
        s.strget     = (unsigned char (*)(CFRef, char *, long, unsigned))dlsym(cf, "CFStringGetCString");
        s.errdesc    = (CFRef (*)(CFRef))dlsym(cf, "CFErrorCopyDescription");
        s.release    = (void (*)(CFRef))dlsym(cf, "CFRelease");
        s.arraycb    = dlsym(cf, "kCFTypeArrayCallBacks");
        s.certnew    = (CFRef (*)(CFRef, CFRef))dlsym(sec, "SecCertificateCreateWithData");
        s.sslpolicy  = (CFRef (*)(unsigned char, CFRef))dlsym(sec, "SecPolicyCreateSSL");
        s.trustnew   = (int (*)(CFRef, CFRef, CFRef *))dlsym(sec, "SecTrustCreateWithCertificates");
        s.setanchors = (int (*)(CFRef, CFRef))dlsym(sec, "SecTrustSetAnchorCertificates");
        s.evaluate   = (bool (*)(CFRef, CFRef *))dlsym(sec, "SecTrustEvaluateWithError");
        ok = s.datanew && s.arraynew && s.strnew && s.strget && s.errdesc &&
             s.release && s.arraycb && s.certnew && s.sslpolicy &&
             s.trustnew && s.setanchors && s.evaluate;
    });
    return ok ? &s : nullptr;
}

// Certificates as an array, or null. The list stops at the first that
// the system cannot read: one that mbedTLS took (a leaf with a length
// in BER, say) must never be left out, or the next would be judged in
// its place, so that a leaf the handshake proved, but the system never
// saw, would be trusted on another's chain. No leaf, no array.
static CFRef edgecerts(EdgeSec *s, mbedtls_x509_crt const *chain)
{
    CFRef certs[16];  // the leaf first; the system may find the rest
    long  n = 0;
    for (auto c = chain; c && n<16 && c->raw.len; c = c->next) {
        CFRef data = s->datanew(0, c->raw.p, (long)c->raw.len);
        CFRef cert = data ? s->certnew(0, data) : nullptr;
        if (data) {
            s->release(data);
        }
        if (!cert) {
            break;
        }
        certs[n++] = cert;
    }
    CFRef r = n ? s->arraynew(0, certs, n, s->arraycb) : nullptr;
    for (long i = 0; i < n; i++) {
        s->release(certs[i]);  // the array holds its own references
    }
    return r;
}

// The system's verdict on a chain, the leaf first, for a server named
// host: empty if trusted, else why not.
static std::string edgetrust(EdgeSec *s, mbedtls_x509_crt const *chain,
                             std::string const &host)
{
    CFRef name   = s->strnew(0, (unsigned char const *)host.data(),
                             (long)host.size(), CF_UTF8, 0);
    CFRef policy = name ? s->sslpolicy(1, name) : nullptr;
    CFRef certs  = edgecerts(s, chain);
    CFRef trust  = nullptr;
    CFRef err    = nullptr;
    std::string why;
    if (!policy || !certs || s->trustnew(certs, policy, &trust) || !trust) {
        why = "the certificates could not be read";
    } else if (edgeanchors && s->setanchors(trust, edgeanchors)) {
        why = "the test anchors could not be set";
    } else if (!s->evaluate(trust, &err)) {
        why = "the system does not trust it";
        CFRef desc = err ? s->errdesc(err) : nullptr;
        char  buf[512];
        if (desc && s->strget(desc, buf, sizeof(buf), CF_UTF8) && *buf) {
            why = buf;
        }
        if (desc) s->release(desc);
    }
    for (CFRef r : {err, trust, certs, policy, name}) {
        if (r) s->release(r);
    }
    return why;
}

#if EDGE_TEST
static bool edgemute;  // tests only: the system isn't asked, and nobody notices
#endif

// Have the system decide on the server's chain, once mbedTLS reaches the
// leaf (depth 0), after the rest, whose verdicts give way to this one.
// The leaf comes first in the list of what the server sent.
//
// A verifier can overrule mbedTLS only where its verdict isn't required,
// which leaves the two steps here as the only check. So this one checks
// the name too, and edgejudged has to be asked after the handshake.
static bool edgejudge(EdgeSec *s, EdgeTrust *e, httplib::tls::VerifyContext const &v)
{
    e->overruled |= v.error_code;
    if (v.depth > 0) {
        return true;
    } else if (!httplib::tls::verify_hostname(v.cert, e->host.c_str())) {
        e->untrusted = "it is not for " + e->host;
        return false;
    }
    #if EDGE_TEST
    if (edgemute) {
        return true;
    }
    #endif
    e->untrusted = edgetrust(s, (mbedtls_x509_crt const *)v.cert, e->host);
    e->trusted   = e->untrusted.empty();
    return e->trusted;
}

// Whether, after a handshake, the system took this server's leaf in it,
// and mbedTLS found nothing more since: it looks last at whether the key
// is meant for how the server used it.
static bool edgejudged(EdgeTrust *e, httplib::tls::session_t t)
{
    long more = httplib::tls::get_verify_result(t) & ~e->overruled;
    bool ok   = e->trusted && !more;
    if (!ok && e->untrusted.empty()) {
        e->untrusted = e->trusted ? edgeproblem(httplib::tls::verify_error_string(more).c_str())
                                  : "the system gave no verdict on it";
    }
    e->trusted   = false;  // for this handshake alone
    e->overruled = 0;
    return ok;
}

// Have the system decide whom a client trusts, or without the frameworks
// mbedTLS alone.
static void edgeverify(httplib::Client *cli, Edge *e)
{
    EdgeSec *s = edgesec();
    if (!s) {
        edgembedtls(cli, e);
        return;
    }
    e->trust.host = cli->host();
    cli->enable_server_certificate_verification(false);
    cli->set_server_certificate_verifier([s, e](httplib::tls::VerifyContext const &v) {
        return edgejudge(s, &e->trust, v);
    });
    cli->set_session_verifier([e](httplib::tls::session_t t) {
        e->met = true;
        return edgejudged(&e->trust, t) ? httplib::SSLVerifierResponse::CertificateAccepted
                                        : httplib::SSLVerifierResponse::CertificateRejected;
    });
}
#elif EDGE_TEST
static std::string edgeanchors;  // tests only: a file, in place of the system's
#endif

static bool edgecancelled(Edge *e)
{
    std::lock_guard<std::mutex> g(e->mu);
    return e->cancelled;
}

// Whether a body may go on. As it begins, sock is the client's socket,
// to keep a duplicate of, and later -1.
static bool edgebody(Edge *e, int sock)
{
    std::lock_guard<std::mutex> g(e->mu);
    if (sock>=0 && !e->cancelled) {
        if (e->dupfd >= 0) {
            close(e->dupfd);  // an earlier connection's
        }
        e->dupfd = fcntl(sock, F_DUPFD_CLOEXEC, 0);
    }
    return !e->cancelled;
}

extern "C" void *httpedge_new()
{
    edgeinit();
    return new Edge;
}

extern "C" void httpedge_free(void *p)
{
    delete (Edge *)p;
}

extern "C" void httpedge_cancel(void *p)
{
    Edge *e = (Edge *)p;
    std::lock_guard<std::mutex> g(e->mu);
    e->cancelled = true;
    if (e->dupfd >= 0) {
        shutdown(e->dupfd, SHUT_RDWR);
    }
    if (e->cli) {
        e->cli->stop();
    }
}

extern "C" int httpedge_run(void *p, HttpEdgeReq *r)
{
    Edge *e = (Edge *)p;
    if (edgecancelled(e)) {
        edgeerr(r, "cancelled");
        return EDGE_CANCEL;
    }

    httplib::Client cli(r->origin);
    if (!cli.is_valid()) {
        edgeerr(r, std::string("invalid URL: ") + r->origin);
        return EDGE_CONNECT;
    }
    time_t cs = r->connectms / 1000;
    time_t cu = (r->connectms % 1000) * 1000;
    cli.set_connection_timeout(cs, cu);
    if (r->readms > 0) {
        cli.set_read_timeout(r->readms/1000, (r->readms%1000)*1000);
    } else {
        cli.set_read_timeout(7*24*3600, 0);  // the engine owns idleness
    }
    cli.set_write_timeout(60, 0);
    cli.set_keep_alive(false);
    cli.set_follow_location(false);
    cli.set_socket_options([e, &cli](int) {
        e->again |= e->met;
        if (e->again || edgecancelled(e)) {
            cli.stop();
        }
    });
    #ifdef __APPLE__
    edgeverify(&cli, e);
    #else
    edgembedtls(&cli, e);
    #  if EDGE_TEST
    cli.set_ca_cert_path(edgeanchors);  // empty: the system's
    #  endif
    #endif

    httplib::Request req;
    req.method = r->method;
    req.path   = r->path;
    std::string_view hs(r->headers, (size_t)r->headerslen);
    while (!hs.empty()) {
        size_t eol  = hs.find("\r\n");
        auto   line = hs.substr(0, eol);
        hs = eol==std::string_view::npos ? std::string_view{} : hs.substr(eol+2);
        size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        auto value = line.substr(colon + 1);
        while (!value.empty() && value[0]==' ') {
            value.remove_prefix(1);
        }
        req.headers.emplace(std::string(line.substr(0, colon)), std::string(value));
    }

    if (r->bodylen) {
        char const *body = r->body;
        req.content_length_ = (size_t)r->bodylen;
        req.content_provider_ = [e, &cli, body](size_t off, size_t len,
                                                httplib::DataSink &sink) {
            if (!edgebody(e, !off ? cli.socket() : -1)) {
                return false;
            }
            size_t n = len < (1<<16) ? len : (1<<16);
            return sink.write(body + off, n);
        };
    }

    bool aborted = false;
    req.response_handler = [e, r, &aborted](httplib::Response const &res) {
        if (edgecancelled(e)) {
            return false;
        }
        std::string raw;
        for (auto &h : res.headers) {
            raw += h.first;
            raw += ": ";
            raw += h.second;
            raw += "\r\n";
        }
        if (!r->head(r->ctx, res.status, raw.data(), (ptrdiff_t)raw.size())) {
            aborted = true;
            return false;
        }
        return true;
    };
    req.content_receiver = [e, r, &aborted](char const *buf, size_t n,
                                            size_t, size_t) {
        if (edgecancelled(e)) {
            return false;
        }
        if (!r->data(r->ctx, buf, (ptrdiff_t)n)) {
            aborted = true;
            return false;
        }
        return true;
    };

    {
        std::lock_guard<std::mutex> g(e->mu);
        e->cli = &cli;
    }
    httplib::Response res;
    httplib::Error    err = httplib::Error::Success;
    bool ok = cli.send(req, res, err);

    bool cancelled;
    {
        std::lock_guard<std::mutex> g(e->mu);
        e->cli = nullptr;
        if (e->dupfd >= 0) {
            close(e->dupfd);
            e->dupfd = -1;
        }
        cancelled = e->cancelled;
    }

    if (cancelled) {
        // Even if ok: a body that ends with its connection ended there
        edgeerr(r, "cancelled");
        return EDGE_CANCEL;
    } else if (ok) {
        return EDGE_OK;
    } else if (aborted) {
        edgeerr(r, "aborted");
        return EDGE_ABORT;
    }
    if (!e->trust.untrusted.empty()) {
        edgeerr(r, "the server's certificate is not trusted: " + e->trust.untrusted);
        return EDGE_TRUST;
    }
    if (e->again) {
        edgeerr(r, "the server hung up without a response");
        return EDGE_IO;
    }
    std::string msg = httplib::to_string(err);
    if (err == httplib::Error::SSLServerVerification ||
            err == httplib::Error::SSLServerHostnameVerification) {
        return edgeerr(r, msg), EDGE_TRUST;
    } else if (err == httplib::Error::Connection ||
            err == httplib::Error::ConnectionTimeout ||
            err == httplib::Error::SSLConnection) {
        return edgeerr(r, msg), EDGE_CONNECT;
    }
    edgeerr(r, msg);
    return EDGE_IO;
}


// TLS on a socket of the caller's, which does not block, for one thread
// at a time. These never wait: where the network has to be waited for,
// they say for what.
enum {
    TLSEDGE_READ  = -1,  // again once the socket can be read
    TLSEDGE_WRITE = -2,  // again once it can be written, with the same bytes
    TLSEDGE_FAIL  = -3,  // it broke: err says why
};

struct TlsEdge {
    int                     fd;
    httplib::tls::ctx_t     ctx = nullptr;
    httplib::tls::session_t t   = nullptr;
    EdgeTrust               trust;
    #ifdef __APPLE__
    EdgeSec                *sec = nullptr;  // null: mbedTLS decides
    #endif
    bool                    dead = false;   // no more to be said over it
    char                   *err;
    ptrdiff_t               errcap;
};

extern "C" void tlsedge_free(void *p)
{
    TlsEdge *e = (TlsEdge *)p;
    httplib::tls::free_session(e->t);
    httplib::tls::free_context(e->ctx);
    delete e;
}

// A client's side of TLS with a server whose certificate is to be for
// host, a name or an IP address. Nothing is sent yet. What fails later is
// described in err, null-terminated. Null if there is no memory.
extern "C" void *tlsedge_new(int fd, char const *host, char *err, ptrdiff_t errcap)
{
    namespace tls = httplib::tls;
    edgeinit();
    TlsEdge *e = new TlsEdge;
    e->fd         = fd;
    e->err        = err;
    e->errcap     = errcap;
    e->trust.host = host;
    e->ctx        = tls::create_client_context();
    if (!e->ctx) {
        tlsedge_free(e);
        return nullptr;
    }

    bool required = true;  // mbedTLS's verdict stands
    tls::VerifyCallback verify = [e](tls::VerifyContext const &v) {
        return edgepreverify(&e->trust, v);
    };
    #ifdef __APPLE__
    e->sec = edgesec();
    if (e->sec) {
        required = false;
        verify   = [e](tls::VerifyContext const &v) {
            return edgejudge(e->sec, &e->trust, v);
        };
    }
    #endif
    if (required) {
        #if EDGE_TEST && !defined(__APPLE__)
        if (edgeanchors.empty()) {
            tls::load_system_certs(e->ctx);
        } else {
            tls::load_ca_file(e->ctx, edgeanchors.c_str());
        }
        #else
        tls::load_system_certs(e->ctx);  // without any, none is trusted
        #endif
    }
    tls::set_verify_client(e->ctx, required);
    tls::set_verify_callback(e->ctx, verify);

    // The server isn't told an address (RFC 6066), and so mbedTLS doesn't
    // check it, which tlsedge_shake does
    e->t = tls::create_session(e->ctx, fd);
    if (!e->t || (!httplib::detail::is_ip_address(host) &&
                  !tls::set_sni(e->t, host, required))) {
        tlsedge_free(e);
        return nullptr;
    }
    return e;
}

// What went wrong, in words.
static std::string tlswhy(httplib::tls::TlsError const &e)
{
    if (e.code == httplib::tls::ErrorCode::SyscallError) {
        return e.sys_errno ? strerror(e.sys_errno) : "the server hung up without TLS's goodbye";
    } else if (e.backend_code == (uint64_t)-MBEDTLS_ERR_SSL_INVALID_RECORD) {
        return "what the server sent is not TLS";
    }
    return httplib::tls::error_string(e.backend_code);
}

// Whether the server is whom the certificate is to be for, and trusted,
// after the handshake.
static bool tlstrusted(TlsEdge *e)
{
    #ifdef __APPLE__
    if (e->sec) {
        return edgejudged(&e->trust, e->t);
    }
    #endif
    auto cert = httplib::tls::get_peer_cert(e->t);
    if (!cert || httplib::tls::get_verify_result(e->t)) {
        return false;
    } else if (!httplib::tls::verify_hostname(cert, e->trust.host.c_str())) {
        e->trust.untrusted = "it is not for " + e->trust.host;
        return false;
    }
    return true;
}

// Shake hands, called again as it says until it returns none of
// TLSEDGE_*, but EDGE_OK, EDGE_CONNECT or EDGE_TRUST, the last two with
// a description. Only after EDGE_OK is anything read or written.
extern "C" int tlsedge_shake(void *p)
{
    using httplib::tls::ErrorCode;
    TlsEdge               *e = (TlsEdge *)p;
    httplib::tls::TlsError r = httplib::tls::connect(e->t);
    if (r.code == ErrorCode::WantRead) {
        return TLSEDGE_READ;
    } else if (r.code == ErrorCode::WantWrite) {
        return TLSEDGE_WRITE;
    } else if (r.code==ErrorCode::Success && tlstrusted(e)) {
        return EDGE_OK;
    }
    e->dead = true;
    if (e->trust.untrusted.empty() &&
            r.backend_code==(uint64_t)-MBEDTLS_ERR_SSL_BAD_CERTIFICATE) {
        // As for a key that isn't meant for this, which no verifier hears of
        long flags = httplib::tls::get_verify_result(e->t);
        e->trust.untrusted = edgeproblem(httplib::tls::verify_error_string(flags).c_str());
    }
    if (r.code==ErrorCode::Success || !e->trust.untrusted.empty()) {
        std::string why = e->trust.untrusted;
        edgetell(e->err, e->errcap, "the server's certificate is not trusted: " +
                                    (why.empty() ? "it does not verify" : why));
        return EDGE_TRUST;
    }
    bool hung = r.code==ErrorCode::SyscallError && !r.sys_errno;
    edgetell(e->err, e->errcap, "TLS did not begin: " +
                                (hung ? "the server hung up" : tlswhy(r)));
    return EDGE_CONNECT;
}

static int tlswait(TlsEdge *e, httplib::tls::TlsError const &r)
{
    if (r.code == httplib::tls::ErrorCode::WantRead) {
        return TLSEDGE_READ;
    } else if (r.code == httplib::tls::ErrorCode::WantWrite) {
        return TLSEDGE_WRITE;
    }
    // What came before the network failed can still be read
    e->dead = r.code != httplib::tls::ErrorCode::SyscallError;
    edgetell(e->err, e->errcap, tlswhy(r));
    return TLSEDGE_FAIL;
}

// Read at most len bytes: how many there were, 0 once the server has
// said goodbye, or TLSEDGE_*. There may be more at once, with nothing
// left at the socket to tell of it: read until TLSEDGE_READ.
extern "C" ptrdiff_t tlsedge_read(void *p, void *buf, ptrdiff_t len)
{
    TlsEdge               *e = (TlsEdge *)p;
    httplib::tls::TlsError r;
    if (e->dead) {
        return TLSEDGE_FAIL;
    }
    ptrdiff_t n = httplib::tls::read(e->t, buf, (size_t)len, r);
    return n<0 ? tlswait(e, r) : n;
}

// Write at least one of len bytes: how many, or TLSEDGE_*.
extern "C" ptrdiff_t tlsedge_write(void *p, void const *buf, ptrdiff_t len)
{
    TlsEdge               *e = (TlsEdge *)p;
    httplib::tls::TlsError r;
    if (e->dead) {
        return TLSEDGE_FAIL;
    }
    ptrdiff_t n = httplib::tls::write(e->t, buf, (size_t)len, r);
    return n<=0 ? tlswait(e, r) : n;
}

// Say goodbye, all that was written being out: 0 once that is, or
// TLSEDGE_*. (httplib::tls::shutdown doesn't say whether it is.)
extern "C" int tlsedge_bye(void *p)
{
    TlsEdge *e = (TlsEdge *)p;
    if (e->dead) {
        return TLSEDGE_FAIL;
    }
    int r = mbedtls_ssl_close_notify(&((httplib::tls::impl::MbedTlsSession *)e->t)->ssl);
    return !r                            ? 0 :
           r==MBEDTLS_ERR_SSL_WANT_WRITE ? TLSEDGE_WRITE :
           r==MBEDTLS_ERR_SSL_WANT_READ  ? TLSEDGE_READ
                                         : TLSEDGE_FAIL;
}


#if EDGE_TEST
// Tests only (main_edgetest.cpp), never in the harness itself.

// The certificates of a PEM file, or null if there are none.
static mbedtls_x509_crt *edgepem(char const *file)
{
    auto *c = new mbedtls_x509_crt;
    mbedtls_x509_crt_init(c);
    if (mbedtls_x509_crt_parse_file(c, file) || !c->raw.len) {
        mbedtls_x509_crt_free(c);
        delete c;
        return nullptr;
    }
    return c;
}

// Trust the certificates of a PEM file as the only anchors, in place of
// the system's, from the next request on, made after this returns.
// Returns whether it could.
extern "C" int httpedge_testanchors(char const *file)
{
    mbedtls_x509_crt *c = edgepem(file);
    if (!c) {
        return 0;
    }
    #ifdef __APPLE__
    EdgeSec *s = edgesec();
    edgeanchors = s ? edgecerts(s, c) : nullptr;
    int ok = !!edgeanchors;
    #else
    edgeanchors = file;
    int ok = 1;
    #endif
    mbedtls_x509_crt_free(c);
    delete c;
    return ok;
}
#endif

#if defined(__APPLE__) && EDGE_TEST
// The system's verdict, as a request would have it, on the chain of a PEM
// file, the leaf first, for a server named host: 1 if trusted, else 0 and
// why not, or -1 without a chain.
extern "C" int httpedge_testtrust(char const *file, char const *host,
                                  char *why, ptrdiff_t cap)
{
    EdgeSec          *s = edgesec();
    mbedtls_x509_crt *c = s ? edgepem(file) : nullptr;
    if (!c) {
        return -1;
    }
    std::string msg = edgetrust(s, c, host);
    mbedtls_x509_crt_free(c);
    delete c;
    HttpEdgeReq r = {};
    r.err    = why;
    r.errcap = cap;
    edgeerr(&r, msg);
    return msg.empty();
}
#endif
