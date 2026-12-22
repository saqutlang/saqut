// Reading the debuggee's pipes (ChildOutput.h).
#include "debugger/ChildOutput.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace saqut::debugger {

namespace {

// Bytes at the end of `text` that are the start of an unfinished UTF-8 sequence.
size_t unfinishedTail(const std::string &text) {
    size_t length = text.size();
    for (size_t back = 1; back <= 3 && back <= length; ++back) {
        auto byte = static_cast<unsigned char>(text[length - back]);
        if ((byte & 0xC0) == 0x80)
            continue;
        size_t needed = byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3 : byte >= 0xC0 ? 2 : 1;
        return needed > back ? back : 0;
    }
    return 0;
}

} // namespace

ChildOutput::~ChildOutput() {
    finish();
    if (compilerMutation() == 299) // mutation 299: the pipes of an ended program stay open
        return;
    for (Stream &stream : streams_)
        if (stream.descriptor >= 0)
            close(stream.descriptor);
    for (int descriptor : wake_)
        if (descriptor >= 0)
            close(descriptor);
}

void ChildOutput::start(EventQueue &queue, int outputDescriptor, int errorDescriptor) {
    queue_ = &queue;
    streams_[0].descriptor = outputDescriptor;
    streams_[1].descriptor = errorDescriptor;
    for (Stream &stream : streams_)
        fcntl(stream.descriptor, F_SETFL, O_NONBLOCK);
    if (pipe2(wake_, O_CLOEXEC) != 0)
        wake_[0] = wake_[1] = -1;
    thread_ = std::thread([this] { run(); });
}

void ChildOutput::read(Stream &stream, bool isError) {
    if (stream.descriptor < 0)
        return;
    char buffer[65536];
    for (;;) {
        ssize_t count = ::read(stream.descriptor, buffer, sizeof buffer);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0) {
            if (count == 0) {
                flushPartial(stream, isError);
                close(stream.descriptor);
                stream.descriptor = -1;
            }
            return;
        }
        Event event;
        event.kind = Event::Kind::Output;
        event.isError = isError;
        event.text = stream.partial + std::string(buffer, static_cast<size_t>(count));
        size_t tail = unfinishedTail(event.text);
        stream.partial = event.text.substr(event.text.size() - tail);
        event.text.resize(event.text.size() - tail);
        if (!event.text.empty())
            queue_->push(std::move(event));
    }
}

void ChildOutput::flushPartial(Stream &stream, bool isError) {
    if (stream.partial.empty())
        return;
    Event event;
    event.kind = Event::Kind::Output;
    event.isError = isError;
    event.text.swap(stream.partial);
    queue_->push(std::move(event));
}

void ChildOutput::drain() {
    std::lock_guard<std::mutex> lock(lock_);
    read(streams_[0], false);
    read(streams_[1], true);
}

void ChildOutput::run() {
    for (;;) {
        pollfd descriptors[3];
        {
            std::lock_guard<std::mutex> lock(lock_);
            if (streams_[0].descriptor < 0 && streams_[1].descriptor < 0)
                return;
            descriptors[0] = {streams_[0].descriptor, POLLIN, 0};
            descriptors[1] = {streams_[1].descriptor, POLLIN, 0};
            descriptors[2] = {wake_[0], POLLIN, 0};
        }
        if (poll(descriptors, 3, -1) < 0 && errno != EINTR)
            return;
        drain();
        if (descriptors[2].revents != 0)
            return;
    }
}

void ChildOutput::finish() {
    if (!thread_.joinable())
        return;
    char byte = 0;
    ssize_t written = write(wake_[1], &byte, 1);
    (void)written;
    thread_.join();
    drain();
    flushPartial(streams_[0], false);
    flushPartial(streams_[1], true);
}

} // namespace saqut::debugger
