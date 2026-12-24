// The foreign functions of std/stdout.sqt, std/stderr.sqt and `exit` of std/process.sqt.
//  - They write through the same C streams as `print`, so the order of the output is kept.
//  - A closed pipe is an error of the call: SIGPIPE is held back while it writes. `print` behaves
//  as
//    before.
#include "ForeignPrototypes.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "runtime/sigpipe.h"
#include "runtime/terminal_mode.h"
#include "runtime/tsan.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <ctime>
#include <pthread.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

// Writes and flushes under the lock of the stream; 0 or the errno.
int writeStream(FILE *stream, const void *bytes, size_t length) {
    HoldSigpipe hold;
    if (stream == stderr)
        std::fflush(stdout); // what was printed before comes first
    flockfile(stream);
    tsanLocked(stream);
    int error = 0;
    errno = 0;
    if ((length > 0 && fwrite_unlocked(bytes, 1, length, stream) != length) ||
        fflush_unlocked(stream) != 0)
        error = errno != 0 ? errno : EIO;
    clearerr_unlocked(stream);
    tsanUnlocking(stream);
    funlockfile(stream);
    return error;
}

bool writeTo(int32_t stream, const void *bytes, size_t length) {
    int error = writeStream(stream == 2 ? stderr : stdout, bytes, length);
    setForeignError(error);
    return error == 0;
}

} // namespace

extern "C" {

// `stream`: 1 standard output, 2 standard error.
bool rt_stream_write(int32_t stream, void *text) {
    stackHeadroom(); // a thread must not die of a stack overflow holding the stream's lock
    std::string_view bytes = stringBytes(text);
    return writeTo(stream, bytes.data(), bytes.size());
}

bool rt_stream_write_bytes(int32_t stream, void *data) {
    stackHeadroom();
    auto *array = static_cast<ArrayHeader *>(data);
    return writeTo(stream, array->data, static_cast<size_t>(array->len));
}

// What has been written goes out, and the process ends at once: no thread is waited for.
void rt_process_exit(int32_t code) {
    stackHeadroom();
    {
        HoldSigpipe hold;
        if (compilerMutation() != 348) // mutation 348: buffered output is lost
            std::fflush(stdout);
        std::fflush(stderr);
    }
    endProcess(code);
}

} // extern "C"

} // namespace saqut::rt
