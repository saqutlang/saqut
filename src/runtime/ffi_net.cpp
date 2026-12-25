// The bodies of std/net.sqt (DECISIONS.md K-129): the arguments are copied before anything parks,
// the results are built when no record is held any more. A failure fills `why` with its text.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/net.h"
#include "runtime/resources.h"
#include "runtime/rt.h"

#include <cerrno>
#include <new>

namespace saqut::rt {

namespace {

std::string bytesOf(void *array) {
    auto *header = static_cast<ArrayHeader *>(array);
    return std::string(static_cast<const char *>(header->data), static_cast<size_t>(header->len));
}

// Runs `body(why)`; running out of memory is its failure, never a panic.
template <class Result, class Body> Result guarded(void *why, Result failed, Body body) {
    std::string text;
    setForeignError(0);
    Result result = failed;
    try {
        result = body(text);
    } catch (const std::bad_alloc &) {
        text = failedBecause(ENOMEM, "out of memory");
    }
    if (result == failed)
        fillBytes(why, text);
    return result;
}

// What the program itself opened is its thread's at once; std modules that use `net` inside (the
// accept loop and the client of `http`) do not come through here.
int64_t listed(int64_t id, ResourceCloser close) {
    if (id > 0)
        resourceOpened(close, id);
    return id;
}

} // namespace

extern "C" {

int64_t rt_net_listen(void *address, int32_t port, void *why) {
    stackHeadroom();
    int64_t id = guarded(why, int64_t(-1), [&](std::string &text) {
        return netListen(std::string(stringBytes(address)), port, text);
    });
    return listed(id, netCloseListener);
}

int64_t rt_net_accept(int64_t listener, void *why) {
    stackHeadroom();
    int64_t id =
        guarded(why, int64_t(-1), [&](std::string &text) { return netAccept(listener, text); });
    return listed(id, netCloseConnection);
}

int64_t rt_net_connect(void *host, int32_t port, int32_t timeout, void *why) {
    stackHeadroom();
    int64_t id = guarded(why, int64_t(-1), [&](std::string &text) {
        return netConnect(std::string(stringBytes(host)), port, timeout, text);
    });
    return listed(id, netCloseConnection);
}

bool rt_net_read(int64_t connection, int32_t max, void *into, void *why) {
    stackHeadroom();
    std::string bytes;
    bool read = guarded(why, false,
                        [&](std::string &text) { return netRead(connection, max, bytes, text); });
    if (read)
        fillBytes(into, bytes);
    return read;
}

bool rt_net_write(int64_t connection, void *data, void *why) {
    stackHeadroom();
    return guarded(why, false,
                   [&](std::string &text) { return netWrite(connection, bytesOf(data), text); });
}

bool rt_net_finish_writing(int64_t connection, void *why) {
    stackHeadroom();
    return guarded(why, false,
                   [&](std::string &text) { return netFinishWriting(connection, text); });
}

void rt_net_set_timeout(int64_t connection, int32_t milliseconds) {
    stackHeadroom();
    netSetTimeout(connection, milliseconds);
}

void rt_net_close(int64_t connection) {
    stackHeadroom();
    netCloseConnection(connection);
}

void rt_net_close_listener(int64_t listener) {
    stackHeadroom();
    netCloseListener(listener);
}

int32_t rt_net_local_port(int64_t listener) {
    stackHeadroom();
    return netLocalPort(listener);
}

bool rt_net_local_address(int64_t connection, void *into) {
    stackHeadroom();
    std::string text = netLocalAddress(connection);
    if (!text.empty())
        fillBytes(into, text);
    return !text.empty();
}

bool rt_net_lookup(void *name, void *into, void *why) {
    stackHeadroom();
    std::vector<std::string> addresses;
    bool found = guarded(why, false, [&](std::string &text) {
        return netLookup(std::string(stringBytes(name)), addresses, text);
    });
    if (found)
        fillStrings(into, addresses);
    return found;
}

void *rt_net_remote_address(int64_t connection) {
    stackHeadroom();
    return makeString(netRemoteAddress(connection));
}

int32_t rt_net_remote_port(int64_t connection) {
    stackHeadroom();
    return netRemotePort(connection);
}

int32_t rt_net_open_count() {
    stackHeadroom();
    return static_cast<int32_t>(netOpenCount());
}

} // extern "C"

} // namespace saqut::rt
