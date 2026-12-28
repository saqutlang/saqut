// The plain transport of net_transport.h: non-blocking `recv` and `send` without SIGPIPE.
#include "runtime/net_transport.h"

#include "support/CompilerMutation.h"

#include <cerrno>
#include <sys/socket.h>
#include <sys/types.h>

namespace saqut::rt {

namespace {

TransportStep stepOf(ssize_t count, StepState wanted) {
    if (count >= 0)
        return {StepState::Done, static_cast<size_t>(count), 0};
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return {wanted, 0, 0};
    return {StepState::Failed, 0, errno};
}

TransportStep plainRead(int descriptor, char *into, size_t size) {
    ssize_t count;
    do
        count = recv(descriptor, into, size, 0);
    while (count < 0 && errno == EINTR);
    return stepOf(count, StepState::WantsRead);
}

TransportStep plainWrite(int descriptor, const char *from, size_t size) {
    // mutation 809: writing to a closed peer kills the process
    int flags = compilerMutation() == 809 ? 0 : MSG_NOSIGNAL;
    ssize_t count;
    do
        count = send(descriptor, from, size, flags);
    while (count < 0 && errno == EINTR);
    return stepOf(count, StepState::WantsWrite);
}

TransportStep plainFinishWriting(int descriptor) {
    if (compilerMutation() == 820) // mutation 820: the peer never reads the end
        return {};
    if (shutdown(descriptor, SHUT_WR) != 0)
        return {StepState::Failed, 0, errno};
    return {};
}

class PlainTransport final : public Transport {
  public:
    TransportStep read(int descriptor, char *into, size_t size) override {
        return plainRead(descriptor, into, size);
    }
    TransportStep write(int descriptor, const char *from, size_t size) override {
        return plainWrite(descriptor, from, size);
    }
    TransportStep finishWriting(int descriptor) override {
        return plainFinishWriting(descriptor);
    }
};

} // namespace

const std::shared_ptr<Transport> &plainTransport() {
    // never destroyed, like the table of `net`
    static auto *transport = new std::shared_ptr<Transport>(std::make_shared<PlainTransport>());
    return *transport;
}

} // namespace saqut::rt
