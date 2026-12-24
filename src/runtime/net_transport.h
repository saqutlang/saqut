// How the bytes of a connection move. The plain transport is the socket itself; TLS will be a
// second one behind the same record (docs/research/native-libraries.md §3). A step never blocks:
// it does what it can and says which readiness it needs, which need not be its own direction.
#pragma once

#include <cstddef>

namespace saqut::rt {

enum class StepState : unsigned char { Done, WantsRead, WantsWrite, Failed };

struct TransportStep {
    StepState state = StepState::Done;
    size_t count = 0; // bytes moved when `Done`; a read of 0 is the peer's clean end
    int error = 0;    // the `errno` when `Failed`
};

struct Transport {
    TransportStep (*read)(int descriptor, char *into, size_t size);
    TransportStep (*write)(int descriptor, const char *from, size_t size);
    TransportStep (*finishWriting)(int descriptor);
    // Takes back what the transport holds; the descriptor itself is closed by the table.
    void (*close)(int descriptor);
};

const Transport &plainTransport();

} // namespace saqut::rt
