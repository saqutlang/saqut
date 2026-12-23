// A file descriptor inside a pool job: closed with its scope, the calls retried on `EINTR`.
#pragma once

#include <cerrno>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace saqut::rt {

struct File {
    int descriptor = -1;
    File() = default;
    // Opened without waiting: a FIFO without a peer must not hold a pool thread.
    File(const std::string &path, int flags, int mode = 0666) {
        do
            descriptor = ::open(path.c_str(), flags | O_CLOEXEC | O_NONBLOCK, mode);
        while (descriptor < 0 && errno == EINTR);
    }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File() {
        if (descriptor >= 0)
            ::close(descriptor);
    }
    bool open() const { return descriptor >= 0; }
    // 0 or the errno: a full disk may only show here.
    int close() {
        int result = ::close(descriptor);
        descriptor = -1;
        return result < 0 && errno != EINTR ? errno : 0;
    }
};

// Bytes read (0: the end), or -1.
inline ssize_t readSome(int descriptor, char *into, size_t length) {
    ssize_t got;
    do
        got = ::read(descriptor, into, length);
    while (got < 0 && errno == EINTR);
    return got;
}

// Writes all of it; 0 or the errno.
inline int writeAll(int descriptor, const char *from, size_t length) {
    while (length > 0) {
        ssize_t written = ::write(descriptor, from, length);
        if (written < 0 && errno == EINTR)
            continue;
        if (written < 0)
            return errno;
        from += written;
        length -= static_cast<size_t>(written);
    }
    return 0;
}

} // namespace saqut::rt
