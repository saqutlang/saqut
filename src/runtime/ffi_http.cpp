// The bodies of std/http.sqt (DECISIONS.md K-129): the arguments are copied before anything parks,
// the results are built when no record is held any more. A failure fills `why` with its text.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/http_server.h"
#include "runtime/net.h"
#include "runtime/rt.h"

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

} // namespace

extern "C" {

int64_t rt_http_open(void *address, int32_t port, void *why) {
    stackHeadroom();
    std::string text;
    int64_t server = -1;
    try {
        server = httpOpen(std::string(stringBytes(address)), port, text);
    } catch (const std::bad_alloc &) {
        text = "out of memory";
    }
    if (server < 0)
        fillBytes(why, text);
    return server;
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
    return httpAccept(server);
}

// `texts` <- method, path, query, then name and value of every field.
bool rt_http_request(int64_t exchange, void *texts, void *body) {
    stackHeadroom();
    HttpRequestData request;
    if (!httpTakeRequest(exchange, request))
        return false;
    std::vector<std::string> strings = {std::move(request.method), std::move(request.path),
                                        std::move(request.query)};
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
    std::string text;
    int64_t result = -1;
    try {
        std::vector<std::string> strings = stringsOf(fields);
        HttpFields pairs;
        for (size_t i = 0; i + 1 < strings.size(); i += 2)
            pairs.emplace_back(std::move(strings[i]), std::move(strings[i + 1]));
        result = httpReply(exchange, status, pairs, bytesOfArray(body), text);
    } catch (const std::bad_alloc &) {
        text = "out of memory";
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
