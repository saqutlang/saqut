// `Content-Length: N\r\n\r\n` framed JSON messages, the transport of both the language server and
// the debug adapter. Reading is for one thread; writing is locked, any thread may send.
#pragma once

#include <llvm/Support/JSON.h>

#include <mutex>
#include <optional>
#include <string>

namespace saqut {

class MessageStream {
  public:
    MessageStream(int input, int output) : input_(input), output_(output) {}

    // The next message; nullopt at the end of input or when the stream is broken (a header without
    // a usable length, or one that does not end). A body that is not JSON, or nested too deeply,
    // is skipped and counted in badMessages().
    std::optional<llvm::json::Value> read();
    // False when the other side is gone.
    bool write(const llvm::json::Value &message);
    size_t badMessages() const { return badMessages_; }

  private:
    // Reads more input into buffer_; false at the end of input.
    bool fill();
    // Consumes the header block; the body length, or nullopt.
    std::optional<size_t> readHeader();

    static constexpr size_t kMaxBody = size_t{256} << 20;
    static constexpr size_t kMaxHeader = size_t{64} << 10;
    // The JSON parser recurses once per level: a body of brackets would overflow the stack.
    static constexpr size_t kMaxDepth = 512;

    int input_;
    int output_;
    std::string buffer_;
    size_t badMessages_ = 0;
    std::mutex writeLock_;
};

} // namespace saqut
