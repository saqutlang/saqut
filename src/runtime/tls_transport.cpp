// The transport of tls_transport.h. OpenSSL sees two memory buffers only; the socket is read and
// written here with `recv` and `send`, so nothing blocks and no SIGPIPE is raised. Its error queue
// belongs to the OS thread: it is emptied before and after every call (DECISIONS.md K-171).
#include "runtime/tls_transport.h"

#include "runtime/foreign_library.h"
#include "runtime/foreign_stack.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <sys/socket.h>

namespace saqut::rt {

namespace {

// In the order of `kNames`.
struct TlsApi {
    void *(*newSession)(void *context);
    void (*freeSession)(void *session);
    void (*setAcceptState)(void *session);
    void (*setBuffers)(void *session, void *incoming, void *outgoing);
    void *(*newBuffer)(void *method);
    void *(*memoryMethod)();
    int (*bufferWrite)(void *buffer, const void *data, int length);
    int (*bufferRead)(void *buffer, void *into, int length);
    size_t (*bufferPending)(void *buffer);
    int (*read)(void *session, void *into, int length);
    int (*write)(void *session, const void *data, int length);
    int (*shutdown)(void *session);
    int (*errorKind)(void *session, int result);
    int (*established)(void *session);
    void (*clearErrors)();
    void (*freeContext)(void *context);
    void (*setAlpnChoice)(void *context,
                          int (*choose)(void *, const unsigned char **, unsigned char *,
                                        const unsigned char *, unsigned int, void *),
                          void *argument);
};

constexpr const char *kNames[] = {
    "SSL_new",          "SSL_free",       "SSL_set_accept_state",
    "SSL_set_bio",      "BIO_new",        "BIO_s_mem",
    "BIO_write",        "BIO_read",       "BIO_ctrl_pending",
    "SSL_read",         "SSL_write",      "SSL_shutdown",
    "SSL_get_error",    "SSL_is_init_finished",
    "ERR_clear_error",  "SSL_CTX_free",   "SSL_CTX_set_alpn_select_cb"};

TlsApi api;

// SSL_ERROR_WANT_READ, SSL_ERROR_ZERO_RETURN
constexpr int kWantRead = 2, kZeroReturn = 6;
constexpr size_t kChunk = 16384; // the most a TLS record holds
constexpr int kRounds = 4;       // reads of the socket in one step

int chooseProtocol(void *, const unsigned char **out, unsigned char *outLength,
                   const unsigned char *offered, unsigned int length, void *) {
    static const char wanted[] = "http/1.1";
    constexpr unsigned int size = sizeof wanted - 1;
    for (unsigned int at = 0; at < length; at += 1 + offered[at]) {
        if (offered[at] == size && at + 1 + size <= length &&
            std::memcmp(offered + at + 1, wanted, size) == 0) {
            *out = offered + at + 1;
            *outLength = size;
            return 0; // SSL_TLSEXT_ERR_OK
        }
    }
    // mutation 1382: a client that offers no `http/1.1` is served all the same
    return compilerMutation() == 1382 ? 3 : 2; // NOACK : SSL_TLSEXT_ERR_ALERT_FATAL
}

class TlsTransport final : public Transport {
  public:
    TlsTransport(void *session, void *incoming, void *outgoing)
        : session_(session), incoming_(incoming), outgoing_(outgoing) {}
    ~TlsTransport() override { api.freeSession(session_); }

    TransportStep read(int descriptor, char *into, size_t size) override {
        return onBigStack([&] { return readHere(descriptor, into, size); });
    }

    TransportStep write(int descriptor, const char *from, size_t size) override {
        return onBigStack([&] { return writeHere(descriptor, from, size); });
    }

    TransportStep finishWriting(int descriptor) override {
        sayEnd(descriptor);
        if (::shutdown(descriptor, SHUT_WR) != 0)
            return {StepState::Failed, 0, errno};
        return {};
    }

    // Not on the big stack: also the watcher's thread closes, and an alert needs little of the
    // 16 KiB that a runtime call has (heap.h).
    void close(int descriptor) override { sayEnd(descriptor); }

    void spoil() override {
        // mutation 1383: a cut off response ends like a whole one
        if (compilerMutation() != 1383)
            spoiled_ = true;
    }

  private:
    template <class Step> TransportStep onBigStack(Step step) {
        struct Call {
            Step *step;
            TransportStep done;
        } call{&step, {}};
        runOnForeignStack(
            [](void *raw) {
                auto *call = static_cast<Call *>(raw);
                call->done = (*call->step)();
            },
            &call);
        return call.done;
    }

    // Sends what OpenSSL has written, as far as the socket takes it.
    TransportStep flush(int descriptor) {
        for (;;) {
            if (unsent_.empty()) {
                if (api.bufferPending(outgoing_) == 0)
                    return {};
                unsent_.resize(std::min(api.bufferPending(outgoing_), kChunk * 4));
                int count = api.bufferRead(outgoing_, unsent_.data(),
                                           static_cast<int>(unsent_.size()));
                unsent_.resize(count > 0 ? static_cast<size_t>(count) : 0);
                if (unsent_.empty())
                    return {};
            }
            ssize_t sent = send(descriptor, unsent_.data(), unsent_.size(), MSG_NOSIGNAL);
            if (sent < 0 && errno == EINTR)
                continue;
            if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                return {StepState::WantsWrite, 0, 0};
            if (sent < 0)
                return {StepState::Failed, 0, errno};
            unsent_.erase(0, static_cast<size_t>(sent));
        }
    }

    TransportStep readHere(int descriptor, char *into, size_t size) {
        for (int round = 0;; ++round) {
            api.clearErrors();
            int count = api.read(session_, into, static_cast<int>(std::min(size, kChunk * 4)));
            int kind = count > 0 ? 0 : api.errorKind(session_, count);
            api.clearErrors();
            TransportStep sent = flush(descriptor); // handshake messages, alerts, key updates
            if (count > 0)
                return {StepState::Done, static_cast<size_t>(count), 0};
            if (kind == kZeroReturn)
                return {};
            bool established = api.established(session_);
            if (kind != kWantRead)
                return {StepState::Failed, 0, 0,
                        established ? "TLS error" : "the TLS handshake failed"};
            if (sent.state != StepState::Done)
                return sent; // a half sent handshake flight must get out first
            // only here, right after OpenSSL asked for more: nothing it holds is left behind
            if (round == kRounds)
                return {StepState::WantsRead, 0, 0};
            char data[kChunk];
            ssize_t got = recv(descriptor, data, sizeof data, 0);
            if (got < 0 && errno == EINTR)
                continue;
            if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                return {StepState::WantsRead, 0, 0};
            if (got < 0)
                return {StepState::Failed, 0, errno};
            if (got == 0)
                return {StepState::Failed, 0, 0,
                        "the connection ended without TLS close_notify"};
            if (api.bufferWrite(incoming_, data, static_cast<int>(got)) != got)
                return {StepState::Failed, 0, ENOMEM};
        }
    }

    // `count` is told only when all of its ciphertext is out: the caller writes nothing more
    // after the last one.
    TransportStep writeHere(int descriptor, const char *from, size_t size) {
        TransportStep sent = flush(descriptor);
        if (sent.state != StepState::Done)
            return sent;
        if (writing_ == 0) {
            api.clearErrors();
            int count = api.write(session_, from, static_cast<int>(std::min(size, kChunk)));
            api.clearErrors();
            if (count <= 0)
                return {StepState::Failed, 0, 0, "TLS write failed"};
            writing_ = static_cast<size_t>(count);
            sent = flush(descriptor);
            if (sent.state != StepState::Done)
                return sent;
        }
        size_t count = writing_;
        writing_ = 0;
        return {StepState::Done, count, 0};
    }

    // `close_notify`, once, when the handshake is over and nothing is half sent.
    void sayEnd(int descriptor) {
        // mutation 1384: a connection is closed without `close_notify`
        if (compilerMutation() == 1384 || ended_ || spoiled_ || writing_ != 0 ||
            !api.established(session_))
            return;
        ended_ = true;
        api.clearErrors();
        api.shutdown(session_);
        api.clearErrors();
        flush(descriptor);
    }

    void *session_, *incoming_, *outgoing_;
    std::string unsent_;
    size_t writing_ = 0; // plain bytes whose ciphertext is not all out
    bool ended_ = false, spoiled_ = false;
};

} // namespace

bool tlsBind() {
    static std::mutex *lock = new std::mutex();
    static bool bound = false;
    std::lock_guard<std::mutex> guard(*lock);
    if (bound)
        return true;
    void *addresses[std::size(kNames)];
    static_assert(sizeof api == sizeof addresses, "one address for each name");
    if (!foreignOptionalSymbols(kNames, addresses, std::size(kNames)))
        return false;
    std::memcpy(&api, addresses, sizeof api);
    bound = true;
    return true;
}

std::shared_ptr<void> tlsServerContext(void *context) {
    api.setAlpnChoice(context, chooseProtocol, nullptr);
    return {context, [](void *held) { api.freeContext(held); }};
}

std::shared_ptr<Transport> tlsServerTransport(void *context) {
    api.clearErrors();
    void *session = api.newSession(context);
    if (!session)
        return nullptr;
    void *incoming = api.newBuffer(api.memoryMethod());
    void *outgoing = api.newBuffer(api.memoryMethod());
    api.setBuffers(session, incoming, outgoing);
    api.setAcceptState(session);
    api.clearErrors();
    return std::make_shared<TlsTransport>(session, incoming, outgoing);
}

} // namespace saqut::rt
