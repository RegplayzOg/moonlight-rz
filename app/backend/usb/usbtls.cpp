#include "usbtls.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

static constexpr int CONNECT_LIMIT_MS = 7000;
static constexpr int ADDRESS_LIMIT_MS = 3000;
static constexpr int KEEP_IDLE = 10;
static constexpr int KEEP_EVERY = 5;
static constexpr int KEEP_TRIES = 4;
static constexpr int LOST_AFTER_MS = 30000;
static constexpr size_t HEAD_LIMIT = 64 * 1024;
static constexpr size_t BODY_LIMIT = 256 * 1024;
static constexpr size_t MOST_AT_ONCE = 1024 * 1024;

static int64_t now()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static void holdBrokenPipes()
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
}

struct Address
{
    sockaddr_storage storage = {};
    socklen_t size = 0;
};

static std::vector<Address> lookUp(const std::string &host, uint16_t port, int flags)
{
    std::vector<Address> all;
    addrinfo hints = {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = flags | AI_NUMERICSERV;
    addrinfo *first = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &first) != 0) {
        return all;
    }
    for (addrinfo *one = first; one; one = one->ai_next) {
        if (one->ai_addrlen <= sizeof(sockaddr_storage)) {
            Address address;
            memcpy(&address.storage, one->ai_addr, one->ai_addrlen);
            address.size = one->ai_addrlen;
            all.push_back(address);
        }
    }
    freeaddrinfo(first);
    return all;
}

static std::vector<Address> resolve(const std::string &host, uint16_t port, const UsbBell &stop, int64_t until)
{
    std::vector<Address> all = lookUp(host, port, AI_NUMERICHOST);
    if (!all.empty()) {
        return all;
    }

    struct Shared
    {
        UsbBell done;
        std::vector<Address> found;
    };
    auto shared = std::make_shared<Shared>();
    std::thread([shared, host, port]() {
        shared->found = lookUp(host, port, 0);
        shared->done.ring();
    }).detach();

    pollfd waits[2] = { { stop.handle(), POLLIN, 0 }, { shared->done.handle(), POLLIN, 0 } };
    for (;;) {
        int64_t left = until - now();
        if (left <= 0) {
            return all;
        }
        int count = poll(waits, 2, int(left));
        if (count < 0 && errno != EINTR) {
            return all;
        }
        if (count > 0) {
            return waits[1].revents && !waits[0].revents ? shared->found : all;
        }
    }
}

UsbTls::UsbTls(const UsbBell &stop)
    : m_Stop(stop)
{
}

UsbTls::~UsbTls()
{
    drop();
}

void UsbTls::drop()
{
    if (m_Ssl) {
        holdBrokenPipes();
        ERR_clear_error();
        if (SSL_is_init_finished(m_Ssl)) {
            SSL_shutdown(m_Ssl);
        }
        SSL_free(m_Ssl);
        m_Ssl = nullptr;
    }
    if (m_Context) {
        SSL_CTX_free(m_Context);
        m_Context = nullptr;
    }
    if (m_Fd >= 0) {
        close(m_Fd);
        m_Fd = -1;
    }
    m_Early.clear();
    m_WantsRoom = false;
    m_ClosedByPeer = false;
}

UsbTls::Fault UsbTls::await(short events, int64_t until) const
{
    pollfd waits[2] = { { m_Stop.handle(), POLLIN, 0 }, { m_Fd, events, 0 } };
    for (;;) {
        int64_t left = until - now();
        if (left <= 0) {
            return Dropped;
        }
        int count = poll(waits, 2, int(left));
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0) {
            return Dropped;
        }
        if (waits[0].revents) {
            return Stopped;
        }
        if (waits[1].revents) {
            return Fine;
        }
    }
}

UsbTls::Fault UsbTls::connectTo(const UsbRoute &route, int64_t until)
{
    std::vector<Address> all = resolve(route.host, route.port, m_Stop, until);
    if (m_Stop.rung()) {
        return Stopped;
    }
    for (size_t i = 0; i < all.size(); i++) {
        const Address &one = all[i];
        m_Fd = socket(one.storage.ss_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (m_Fd < 0) {
            continue;
        }
        int result = connect(m_Fd, reinterpret_cast<const sockaddr *>(&one.storage), one.size);
        if (result < 0 && errno == EINPROGRESS) {
            int64_t limit = i + 1 < all.size() ? std::min(until, now() + ADDRESS_LIMIT_MS) : until;
            Fault fault = await(POLLOUT, limit);
            if (fault == Stopped) {
                return Stopped;
            }
            int error = ETIMEDOUT;
            socklen_t size = sizeof(error);
            if (fault == Fine) {
                getsockopt(m_Fd, SOL_SOCKET, SO_ERROR, &error, &size);
            }
            result = error == 0 ? 0 : -1;
        }
        if (result == 0) {
            int on = 1;
            int idle = KEEP_IDLE;
            int every = KEEP_EVERY;
            int tries = KEEP_TRIES;
            unsigned int lost = LOST_AFTER_MS;
            setsockopt(m_Fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
            setsockopt(m_Fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
            setsockopt(m_Fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
            setsockopt(m_Fd, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof(every));
            setsockopt(m_Fd, IPPROTO_TCP, TCP_KEEPCNT, &tries, sizeof(tries));
            setsockopt(m_Fd, IPPROTO_TCP, TCP_USER_TIMEOUT, &lost, sizeof(lost));
            return Fine;
        }
        close(m_Fd);
        m_Fd = -1;
        if (now() >= until) {
            break;
        }
    }
    return Unreachable;
}

static bool useIdentity(SSL_CTX *context, const UsbRoute &route)
{
    bool good = false;
    BIO *certificateText = BIO_new_mem_buf(route.certificate.data(), int(route.certificate.size()));
    BIO *keyText = BIO_new_mem_buf(route.key.data(), int(route.key.size()));
    X509 *certificate = certificateText ? PEM_read_bio_X509(certificateText, nullptr, nullptr, nullptr) : nullptr;
    EVP_PKEY *key = keyText ? PEM_read_bio_PrivateKey(keyText, nullptr, nullptr, nullptr) : nullptr;
    if (certificate && key) {
        good = SSL_CTX_use_certificate(context, certificate) == 1 && SSL_CTX_use_PrivateKey(context, key) == 1;
    }
    EVP_PKEY_free(key);
    X509_free(certificate);
    BIO_free(keyText);
    BIO_free(certificateText);
    return good;
}

static bool samePc(SSL *ssl, const std::string &pinned)
{
    X509 *certificate = SSL_get1_peer_certificate(ssl);
    if (!certificate) {
        return false;
    }
    unsigned char *bytes = nullptr;
    int size = i2d_X509(certificate, &bytes);
    bool same = size > 0 && size_t(size) == pinned.size() && memcmp(bytes, pinned.data(), pinned.size()) == 0;
    OPENSSL_free(bytes);
    X509_free(certificate);
    return same;
}

UsbTls::Fault UsbTls::shake(const UsbRoute &route, int64_t until)
{
    m_Context = SSL_CTX_new(TLS_client_method());
    if (!m_Context) {
        return Unreachable;
    }
    SSL_CTX_set_min_proto_version(m_Context, TLS1_2_VERSION);
    SSL_CTX_set_verify(m_Context, SSL_VERIFY_NONE, nullptr);
    SSL_CTX_set_mode(m_Context, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    SSL_CTX_set_session_cache_mode(m_Context, SSL_SESS_CACHE_OFF);
    if (!useIdentity(m_Context, route)) {
        return Unreachable;
    }
    m_Ssl = SSL_new(m_Context);
    if (!m_Ssl || SSL_set_fd(m_Ssl, m_Fd) != 1) {
        return Unreachable;
    }
    for (;;) {
        ERR_clear_error();
        int result = SSL_connect(m_Ssl);
        if (result == 1) {
            return samePc(m_Ssl, route.pinned) ? Fine : WrongPc;
        }
        int reason = SSL_get_error(m_Ssl, result);
        if (reason != SSL_ERROR_WANT_READ && reason != SSL_ERROR_WANT_WRITE) {
            return Unreachable;
        }
        Fault fault = await(reason == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, until);
        if (fault != Fine) {
            return fault == Stopped ? Stopped : Unreachable;
        }
    }
}

static bool goodbye(int reason, int fault)
{
    if (reason == SSL_ERROR_ZERO_RETURN || (reason == SSL_ERROR_SYSCALL && fault == 0)) {
        return true;
    }
#ifdef SSL_R_UNEXPECTED_EOF_WHILE_READING
    return reason == SSL_ERROR_SSL && ERR_GET_REASON(ERR_peek_error()) == SSL_R_UNEXPECTED_EOF_WHILE_READING;
#else
    return false;
#endif
}

long UsbTls::take(uint8_t *to, size_t most)
{
    if (!m_Early.empty()) {
        size_t part = std::min(most, m_Early.size());
        memcpy(to, m_Early.data(), part);
        m_Early.erase(0, part);
        return long(part);
    }
    if (!m_Ssl) {
        return -1;
    }
    ERR_clear_error();
    errno = 0;
    int count = SSL_read(m_Ssl, to, int(std::min(most, MOST_AT_ONCE)));
    int fault = errno;
    if (count > 0) {
        return count;
    }
    int reason = SSL_get_error(m_Ssl, count);
    switch (reason) {
    case SSL_ERROR_WANT_READ:
        return 0;
    case SSL_ERROR_WANT_WRITE:
        m_WantsRoom = true;
        return 0;
    default:
        m_ClosedByPeer = goodbye(reason, fault);
        return -1;
    }
}

long UsbTls::give(const uint8_t *from, size_t size)
{
    if (!m_Ssl) {
        return -1;
    }
    m_WantsRoom = false;
    ERR_clear_error();
    int count = SSL_write(m_Ssl, from, int(std::min(size, MOST_AT_ONCE)));
    if (count > 0) {
        return count;
    }
    switch (SSL_get_error(m_Ssl, count)) {
    case SSL_ERROR_WANT_READ:
        return 0;
    case SSL_ERROR_WANT_WRITE:
        m_WantsRoom = true;
        return 0;
    default:
        return -1;
    }
}

static std::string trimmed(const std::string &text)
{
    size_t from = text.find_first_not_of(" \t\r");
    size_t to = text.find_last_not_of(" \t\r");
    return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
}

static std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? char(letter + 32) : letter;
    });
    return text;
}

static bool readHead(const std::string &head, UsbAnswer &answer)
{
    size_t at = head.find('\n');
    std::string first = trimmed(head.substr(0, at));
    size_t space = first.find(' ');
    if (first.compare(0, 7, "HTTP/1.") != 0 || space == std::string::npos) {
        return false;
    }
    answer.status = atoi(first.c_str() + space + 1);
    while (at != std::string::npos) {
        size_t next = head.find('\n', at + 1);
        std::string line = head.substr(at + 1, next == std::string::npos ? next : next - at - 1);
        size_t colon = line.find(':');
        if (colon != std::string::npos && colon > 0) {
            answer.fields[lowered(trimmed(line.substr(0, colon)))] = trimmed(line.substr(colon + 1));
        }
        at = next;
    }
    return answer.status >= 100 && answer.status < 600;
}

UsbTls::Fault UsbTls::readAnswer(UsbAnswer &answer, int64_t until)
{
    std::string text;
    size_t body = std::string::npos;
    size_t wanted = std::string::npos;
    uint8_t piece[4096];
    for (;;) {
        if (body == std::string::npos) {
            size_t end = text.find("\r\n\r\n");
            if (end != std::string::npos) {
                if (!readHead(text.substr(0, end), answer)) {
                    return Dropped;
                }
                body = end + 4;
                if (answer.status == 101) {
                    m_Early = text.substr(body);
                    return Fine;
                }
                std::string length = answer.field("content-length");
                if (!length.empty()) {
                    wanted = size_t(strtoull(length.c_str(), nullptr, 10));
                    if (wanted > BODY_LIMIT) {
                        return Dropped;
                    }
                }
            }
            else if (text.size() > HEAD_LIMIT) {
                return Dropped;
            }
        }
        if (body != std::string::npos && text.size() - body >= std::min(wanted, BODY_LIMIT)) {
            answer.body = text.substr(body, std::min(wanted, BODY_LIMIT));
            return Fine;
        }

        long count = take(piece, sizeof(piece));
        if (count > 0) {
            text.append(reinterpret_cast<const char *>(piece), size_t(count));
            continue;
        }
        if (count < 0) {
            if (body == std::string::npos || wanted != std::string::npos) {
                return Dropped;
            }
            answer.body = text.substr(body);
            return Fine;
        }
        Fault fault = await(m_WantsRoom ? POLLOUT : POLLIN, until);
        m_WantsRoom = false;
        if (fault != Fine) {
            return fault;
        }
    }
}

UsbTls::Fault UsbTls::ask(const UsbRoute &route, const std::string &method, const std::string &target, const Fields &fields,
                          UsbAnswer &answer, int patience)
{
    drop();
    holdBrokenPipes();
    answer = UsbAnswer();
    if (!route.usable()) {
        return Unreachable;
    }
    int64_t until = now() + CONNECT_LIMIT_MS;
    Fault fault = connectTo(route, until);
    if (fault == Fine) {
        fault = shake(route, until);
    }
    if (fault != Fine) {
        drop();
        return fault;
    }

    std::string host = route.host.find(':') == std::string::npos ? route.host : '[' + route.host + ']';
    std::string text = method + ' ' + target + " HTTP/1.1\r\nHost: " + host + ':' + std::to_string(route.port) + "\r\n";
    for (const auto &field : fields) {
        text += field.first + ": " + field.second + "\r\n";
    }
    if (method != "GET") {
        text += "Content-Length: 0\r\n";
    }
    text += "\r\n";

    until = now() + patience;
    size_t at = 0;
    while (at < text.size()) {
        long count = give(reinterpret_cast<const uint8_t *>(text.data()) + at, text.size() - at);
        if (count < 0) {
            drop();
            return Dropped;
        }
        at += size_t(count);
        if (count == 0) {
            fault = await(m_WantsRoom ? POLLOUT : POLLIN, until);
            if (fault != Fine) {
                drop();
                return fault;
            }
        }
    }
    fault = readAnswer(answer, until);
    if (fault != Fine || answer.status != 101) {
        drop();
    }
    return fault;
}

std::string UsbTls::escape(const std::string &text)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string all;
    for (unsigned char letter : text) {
        if ((letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z')
                || letter == '-' || letter == '_' || letter == '.' || letter == '~') {
            all += char(letter);
        }
        else {
            all += '%';
            all += digits[letter >> 4];
            all += digits[letter & 15];
        }
    }
    return all;
}
