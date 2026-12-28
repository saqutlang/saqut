// The bodies of std/http.sqt (DECISIONS.md K-129): the arguments are copied before anything parks,
// the results are built when no record is held any more. A failure fills `why` with its text.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/http_server.h"
#include "runtime/net.h"
#include "runtime/resources.h"
#include "runtime/rt.h"

#include <cerrno>
#include <new>

namespace saqut::rt {

namespace {

std::vector<std::string> stringsOf(void *array) {
    auto *header = static_cast<ArrayHeader *>(array);
    std::vector<std::string> strings;
    for (int64_t i = 0; i < header->len; ++i)
        strings.emplace_back(stringBytes(static_cast<void **>(header->data)[i]));
    return strings;
}

std::string bytesOfArray(void *array) {
    auto *header = static_cast<ArrayHeader *>(array);
    return std::string(static_cast<const char *>(header->data), static_cast<size_t>(header->len));
}

HttpFields pairsOf(void *array) {
    std::vector<std::string> strings = stringsOf(array);
    HttpFields pairs;
    for (size_t i = 0; i + 1 < strings.size(); i += 2)
        pairs.emplace_back(std::move(strings[i]), std::move(strings[i + 1]));
    return pairs;
}

} // namespace

extern "C" {

int64_t rt_http_open(void *address, int32_t port, void *settings, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    int64_t server = -1;
    try {
        auto *header = static_cast<ArrayHeader *>(settings);
        const auto *values = static_cast<const int64_t *>(header->data);
        server =
            httpOpen(std::string(stringBytes(address)), port, {values, values + header->len}, text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (server < 0)
        fillBytes(why, text);
    else
        resourceOpened(httpClose, server);
    return server;
}

bool rt_http_tls_serve(int64_t server, int64_t context) {
    stackHeadroom();
    return httpServeTls(server, reinterpret_cast<void *>(context));
}

int32_t rt_http_tls_replace(int64_t server, int64_t context) {
    stackHeadroom();
    return static_cast<int32_t>(httpReplaceTls(server, reinterpret_cast<void *>(context)));
}

int32_t rt_http_port(int64_t server) {
    stackHeadroom();
    return httpPort(server);
}

int64_t rt_http_next_connection(int64_t server) {
    stackHeadroom();
    return httpNextConnection(server);
}

void rt_http_serve(int64_t connection) {
    stackHeadroom();
    try {
        httpServe(connection);
    } catch (const std::bad_alloc &) {
        netCloseConnection(connection);
    }
}

int64_t rt_http_accept(int64_t server) {
    stackHeadroom();
    int64_t exchange = httpAccept(server);
    if (exchange > 0)
        resourceOpened(httpAbandon, exchange);
    return exchange;
}

// `texts` <- method, path, query, address, then name and value of every field.
bool rt_http_request(int64_t exchange, void *texts, void *body) {
    stackHeadroom();
    HttpRequestData request;
    if (!httpTakeRequest(exchange, request)) {
        resourceForget(httpAbandon, exchange); // over before it was handed out
        return false;
    }
    std::vector<std::string> strings = {std::move(request.method), std::move(request.path),
                                        std::move(request.query), std::move(request.address)};
    for (auto &[name, value] : request.headers) {
        strings.push_back(std::move(name));
        strings.push_back(std::move(value));
    }
    fillStrings(texts, strings);
    fillBytes(body, request.body);
    return true;
}

// `fields`: name and value of every field of the response.
int64_t rt_http_reply(int64_t exchange, int32_t status, void *fields, void *body, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    int64_t result = -1;
    try {
        result = httpReply(exchange, status, pairsOf(fields), bytesOfArray(body), text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (result < 0)
        fillBytes(why, text);
    return result;
}

bool rt_http_read_body(int64_t exchange, int32_t max, void *into, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string data, text;
    bool fine = false;
    try {
        fine = httpReadBody(exchange, max, data, text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    fillBytes(fine ? into : why, fine ? data : text);
    return fine;
}

bool rt_http_start(int64_t exchange, int32_t status, void *fields, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    bool fine = false;
    try {
        fine = httpStart(exchange, status, pairsOf(fields), text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (!fine)
        fillBytes(why, text);
    return fine;
}

bool rt_http_body_write(int64_t exchange, void *data, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    bool fine = false;
    try {
        fine = httpBodyWrite(exchange, bytesOfArray(data), text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (!fine)
        fillBytes(why, text);
    return fine;
}

int64_t rt_http_body_close(int64_t exchange, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    int64_t result = httpBodyClose(exchange, text);
    if (result < 0)
        fillBytes(why, text);
    return result;
}

int64_t rt_http_upgrade(int64_t exchange, void *fields, void *why) {
    stackHeadroom();
    setForeignError(0);
    std::string text;
    int64_t result = -1;
    try {
        result = httpUpgrade(exchange, pairsOf(fields), text);
        if (result > 0)
            resourceOpened(netCloseConnection, result);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (result < 0)
        fillBytes(why, text);
    return result;
}

void rt_http_close(int64_t server) {
    stackHeadroom();
    httpClose(server);
}

} // extern "C"

} // namespace saqut::rt
