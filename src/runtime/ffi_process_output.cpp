// Pipes as channels. The output of a started process as `channel<byte[]>`: the pipe is read only
// when the program asks, so what nobody reads stays in it and makes the child wait.
#include "runtime/RuntimeFunctions.h"
#include "runtime/channel.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/pipe_source.h"
#include "runtime/process.h"
#include "runtime/rt.h"
#include "runtime/sources.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <mutex>
#include <unistd.h>

namespace saqut::rt {

bool PipeSource::pull(int64_t &value) {
    rt_yield(); // a writer that never stops must not keep the worker to itself
    char buffer[kChunk];
    for (;;) {
        ssize_t count = 0;
        {
            std::lock_guard<std::mutex> lock(lock_);
            if (descriptor_ < 0)
                return false;
            count = read(descriptor_, buffer, limit());
            bool again = count < 0 && (errno == EAGAIN || errno == EINTR);
            // mutation 406: an empty pipe is taken for its end
            if (count == 0 || (count < 0 && (!again || compilerMutation() == 406))) {
                closeDescriptor(descriptor_);
                descriptor_ = -1;
                return false;
            }
            if (count < 0 && armDescriptor(descriptor_, IoDirection::Read) != WaitResult::Ready)
                return false;
        }
        if (count > 0) {
            value = make(buffer, static_cast<size_t>(count));
            return true;
        }
        awaitDescriptor();
    }
}

void PipeSource::stop() {
    std::lock_guard<std::mutex> lock(lock_);
    if (descriptor_ >= 0)
        closeDescriptor(descriptor_);
    descriptor_ = -1;
}

namespace {

class Output final : public PipeSource {
  public:
    Output(int descriptor, const TypeDesc *desc)
        : PipeSource(descriptor), desc_(desc), id(sourceAdd(this)) {}
    ~Output() override { sourceRemove(id); }

  private:
    int64_t make(const char *bytes, size_t count) override {
        void *array = rt_array_new(desc_, static_cast<int64_t>(count));
        fillBytes(array, {bytes, count});
        return reinterpret_cast<int64_t>(array);
    }

    const TypeDesc *desc_;

  public:
    const int64_t id;
};

} // namespace

int64_t readChannelFrom(void *channel, int descriptor, const void *sample) {
    auto &target = *static_cast<Channel *>(static_cast<Handle *>(channel));
    auto *source = new Output(descriptor, static_cast<const ArrayHeader *>(sample)->desc);
    target.source = source;
    return source->id;
}

} // namespace saqut::rt
