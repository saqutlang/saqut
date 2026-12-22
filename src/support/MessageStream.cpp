#include "support/MessageStream.h"

#include <llvm/Support/raw_ostream.h>

#include <cerrno>
#include <strings.h>
#include <unistd.h>

namespace saqut {

namespace {

// True when the brackets outside strings nest deeper than `limit`.
bool nestsDeeperThan(llvm::StringRef body, size_t limit) {
    size_t depth = 0;
    bool inString = false;
    for (size_t i = 0; i < body.size(); ++i) {
        char c = body[i];
        if (inString) {
            if (c == '\\')
                ++i;
            else if (c == '"')
                inString = false;
        } else if (c == '"') {
            inString = true;
        } else if (c == '[' || c == '{') {
            if (++depth > limit)
                return true;
        } else if ((c == ']' || c == '}') && depth > 0) {
            --depth;
        }
    }
    return false;
}

} // namespace

bool MessageStream::fill() {
    char chunk[65536];
    ssize_t count;
    do
        count = ::read(input_, chunk, sizeof chunk);
    while (count < 0 && errno == EINTR);
    if (count <= 0)
        return false;
    buffer_.append(chunk, size_t(count));
    return true;
}

std::optional<size_t> MessageStream::readHeader() {
    size_t end;
    while ((end = buffer_.find("\r\n\r\n")) == std::string::npos)
        if (buffer_.size() > kMaxHeader || !fill())
            return std::nullopt;
    if (end > kMaxHeader)
        return std::nullopt;
    std::optional<size_t> length;
    constexpr std::string_view kName = "content-length:";
    for (size_t at = 0; at < end;) {
        size_t lineEnd = buffer_.find("\r\n", at);
        std::string line = buffer_.substr(at, lineEnd - at);
        if (line.size() > kName.size() &&
            strncasecmp(line.c_str(), kName.data(), kName.size()) == 0) {
            const char *digits = line.c_str() + kName.size();
            char *rest = nullptr;
            errno = 0;
            unsigned long long value = std::strtoull(digits, &rest, 10);
            if (rest != digits && *rest == 0 && errno == 0 && value <= kMaxBody &&
                line.find('-', kName.size()) == std::string::npos)
                length = size_t(value);
        }
        at = lineEnd + 2;
    }
    buffer_.erase(0, end + 4);
    return length;
}

std::optional<llvm::json::Value> MessageStream::read() {
    for (;;) {
        std::optional<size_t> length = readHeader();
        if (!length)
            return std::nullopt;
        while (buffer_.size() < *length)
            if (!fill())
                return std::nullopt;
        llvm::StringRef body = llvm::StringRef(buffer_).take_front(*length);
        if (nestsDeeperThan(body, kMaxDepth)) {
            buffer_.erase(0, *length);
            badMessages_++;
            continue;
        }
        llvm::Expected<llvm::json::Value> message = llvm::json::parse(body);
        buffer_.erase(0, *length);
        if (message)
            return std::move(*message);
        llvm::consumeError(message.takeError());
        badMessages_++;
    }
}

bool MessageStream::write(const llvm::json::Value &message) {
    std::string body;
    llvm::raw_string_ostream(body) << message;
    std::string text = "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    std::lock_guard<std::mutex> guard(writeLock_);
    for (size_t done = 0; done < text.size();) {
        ssize_t count = ::write(output_, text.data() + done, text.size() - done);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return false;
        done += size_t(count);
    }
    return true;
}

} // namespace saqut
