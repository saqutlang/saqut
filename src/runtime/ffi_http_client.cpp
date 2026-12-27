// The bodies of the client half of std/http.sqt: copies the arguments in and the results out.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/http_client.h"
#include "runtime/rt.h"

#include <atomic>
#include <cerrno>
#include <new>

namespace saqut::rt {

namespace {

std::string bytesOf(void *array) {
    auto *header = static_cast<ArrayHeader *>(array);
    return std::string(static_cast<const char *>(header->data), static_cast<size_t>(header->len));
}

} // namespace

extern "C" {

// `head`: the request line and the fields, with the empty line; `flags`: 1 HEAD, 2 repeatable,
// 4 the time bounds the body too.
int64_t rt_http_client_send(void *host, int32_t port, void *head, void *body, int32_t flags,
                            int32_t timeout, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    int64_t result = -1;
    try {
        HttpClientRequest request;
        request.host = std::string(stringBytes(host));
        request.port = port;
        request.bytes = std::string(stringBytes(head)) + bytesOf(body);
        request.head = flags & 1;
        request.repeatable = flags & 2;
        request.boundWhole = flags & 4;
        request.timeout = timeout;
        result = httpClientSend(request, text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (result < 0)
        fillBytes(why, text);
    return result;
}

// `texts` <- name and value of every field; the status.
int32_t rt_http_client_head(int64_t id, void *texts) {
    stackHeadroom();
    HttpResponseData response;
    if (!httpClientHead(id, response))
        return 0;
    std::vector<std::string> strings;
    for (auto &[name, value] : response.headers) {
        strings.push_back(std::move(name));
        strings.push_back(std::move(value));
    }
    fillStrings(texts, strings);
    return response.status;
}

bool rt_http_client_read(int64_t id, int32_t max, void *into, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string data, text;
    bool fine = false;
    try {
        fine = httpClientRead(id, max, data, text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    fillBytes(fine ? into : why, fine ? data : text);
    return fine;
}

// The whole body, at most `limit` bytes.
bool rt_http_client_read_all(int64_t id, int32_t limit, void *into, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string whole, data, text;
    bool fine = false;
    try {
        for (;;) {
            fine = httpClientRead(id, 1 << 16, data, text);
            if (!fine || data.empty())
                break;
            if (whole.size() + data.size() > static_cast<size_t>(limit)) {
                text = failedBecause(kErrorTooLarge,
                                     "the body is larger than " + std::to_string(limit) + " bytes");
                fine = false;
                break;
            }
            whole += data;
        }
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
        fine = false;
    }
    fillBytes(fine ? into : why, fine ? whole : text);
    return fine;
}

bool rt_http_client_close(int64_t id) {
    stackHeadroom();
    return httpClientEnd(id);
}

int64_t rt_http_client_begin(int64_t connection, int32_t head, int32_t timeout,
                             int32_t boundWhole) {
    stackHeadroom();
    return httpClientBegin(connection, head, timeout, boundWhole);
}

int32_t rt_http_client_feed(int64_t id, void *data, int32_t ended, int32_t limit, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    HttpFed state = HttpFed::Failed;
    try {
        state = httpClientFeed(id, bytesOf(data), ended, limit, text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (state == HttpFed::Failed)
        fillBytes(why, text);
    return static_cast<int32_t>(state);
}

int32_t rt_http_client_take(int64_t id, int32_t max, void *into, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string data, text;
    HttpFed state = HttpFed::Failed;
    try {
        state = httpClientTake(id, max, data, text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    fillBytes(state == HttpFed::Failed ? why : into, state == HttpFed::Failed ? text : data);
    return static_cast<int32_t>(state);
}

bool rt_http_client_enter(int64_t id, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    bool fine = httpClientEnter(id, text);
    if (!fine)
        fillBytes(why, text);
    return fine;
}

bool rt_http_client_leave(int64_t id) {
    stackHeadroom();
    return httpClientLeave(id);
}

bool rt_http_client_expired(int64_t id) {
    stackHeadroom();
    return httpClientExpired(id);
}

int64_t rt_http_client_connection(int64_t id) {
    stackHeadroom();
    return httpClientConnection(id);
}

void rt_http_client_abandon(int64_t id) {
    stackHeadroom();
    httpClientAbandon(id);
}

// The one SSL_CTX that trusts the system's certificates, built once and shared by all threads:
// reading them takes milliseconds. 0: offers `context`; returns the one that is kept.
int64_t rt_http_tls_context(int64_t context) {
    static std::atomic<int64_t> kept{0};
    int64_t none = 0;
    if (context)
        kept.compare_exchange_strong(none, context);
    return kept.load();
}

} // extern "C"

} // namespace saqut::rt
