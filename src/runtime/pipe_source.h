// A channel source that reads a pipe (channel.h): nothing is read before a `receive` asks.
#pragma once

#include "runtime/channel.h"

#include <cstddef>
#include <mutex>

namespace saqut::rt {

class PipeSource : public ChannelSource {
  public:
    explicit PipeSource(int descriptor) : descriptor_(descriptor) {} // owns it
    ~PipeSource() override { PipeSource::stop(); }
    PipeSource(const PipeSource &) = delete;
    PipeSource &operator=(const PipeSource &) = delete;

    bool pull(int64_t &value) override;
    void stop() override;

  protected:
    static constexpr size_t kChunk = 16 * 1024; // on the stack of a green thread
    // the value made of `count` bytes; `limit` is the most to read for one value
    virtual int64_t make(const char *bytes, size_t count) = 0;
    virtual size_t limit() const { return kChunk; }

  private:
    std::mutex lock_;
    int descriptor_;
};

} // namespace saqut::rt
