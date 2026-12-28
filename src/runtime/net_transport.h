// How the bytes of a connection move. The plain transport is the socket itself; TLS is a second
// one (tls_transport.h, docs/research/https.md). A step never blocks: it does what it can and
// says which readiness it needs, which need not be its own direction. Every step runs under the
// lock of its connection's record.
#pragma once

#include <cstddef>
#include <memory>

namespace saqut::rt {

enum class StepState : unsigned char { Done, WantsRead, WantsWrite, Failed };

struct TransportStep {
    StepState state = StepState::Done;
    size_t count = 0; // bytes moved when `Done`; a read of 0 is the peer's clean end
    int error = 0;    // the `errno` when `Failed`
    const char *reason = nullptr; // when `Failed` for a cause that is no `errno`
};

struct Transport {
    virtual ~Transport() = default;
    virtual TransportStep read(int descriptor, char *into, size_t size) = 0;
    virtual TransportStep write(int descriptor, const char *from, size_t size) = 0;
    virtual TransportStep finishWriting(int descriptor) = 0;
    // The descriptor is about to be closed by the table.
    virtual void close(int) {}
    // What was sent is not a whole message: `close` must not say that the stream ended properly.
    virtual void spoil() {}
};

// One for all plain connections: it holds nothing.
const std::shared_ptr<Transport> &plainTransport();

} // namespace saqut::rt
