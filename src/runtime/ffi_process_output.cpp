// The output of a started process as `channel<byte[]>`: a source that reads the pipe only when the
// program asks, so what nobody reads stays in the pipe and makes the child wait.
#include "runtime/RuntimeFunctions.h"
#include "runtime/channel.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/process.h"
#include "runtime/rt.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <mutex>
#include <unistd.h>

namespace saqut::rt {

namespace {

class PipeSource final : public ChannelSource {
  public:
    PipeSource(int descriptor, const TypeDesc *desc) : descriptor_(descriptor), desc_(desc) {}
    ~PipeSource() override { stop(); }
    PipeSource(const PipeSource &) = delete;
    PipeSource &operator=(const PipeSource &) = delete;

    bool pull(int64_t &value) override {
        rt_yield(); // a child that never stops writing must not keep the worker to itself
        char buffer[16 * 1024];
        for (;;) {
            ssize_t count = 0;
            {
                std::lock_guard<std::mutex> lock(lock_);
                if (descriptor_ < 0)
                    return false;
                count = read(descriptor_, buffer, sizeof buffer);
                bool again = count < 0 && (errno == EAGAIN || errno == EINTR);
                // mutation 406: an empty pipe is taken for its end
                if (count == 0 || (count < 0 && (!again || compilerMutation() == 406))) {
                    closeDescriptor(descriptor_);
                    descriptor_ = -1;
                    return false;
                }
                if (count < 0 &&
                    armDescriptor(descriptor_, IoDirection::Read) != WaitResult::Ready)
                    return false;
            }
            if (count > 0) {
                void *array = rt_array_new(desc_, count);
                fillBytes(array, {buffer, static_cast<size_t>(count)});
                value = reinterpret_cast<int64_t>(array);
                return true;
            }
            awaitDescriptor();
        }
    }

    void stop() override {
        std::lock_guard<std::mutex> lock(lock_);
        if (descriptor_ >= 0)
            closeDescriptor(descriptor_);
        descriptor_ = -1;
    }

  private:
    std::mutex lock_;
    int descriptor_;
    const TypeDesc *desc_;
};

} // namespace

void readChannelFrom(void *channel, int descriptor, const void *sample) {
    auto &target = *static_cast<Channel *>(static_cast<Handle *>(channel));
    target.source = new PipeSource(descriptor, static_cast<const ArrayHeader *>(sample)->desc);
}

} // namespace saqut::rt
