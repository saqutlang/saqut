// The helpers of ffi.h: jobs, the error of a thread, filling the arrays a std wrapper handed in.
#include "runtime/ffi.h"

#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstring>
#include <new>

namespace saqut::rt {

void FileJob::run() {
    try {
        work(*this);
    } catch (const std::bad_alloc &) { // a job never panics: the caller gets the error
        error = ENOMEM;
    }
}

std::shared_ptr<FileJob> fileJob(const void *path, void (*work)(FileJob &)) {
    auto job = std::make_shared<FileJob>();
    job->path = stringBytes(path);
    job->work = work;
    if (job->path.find('\0') != std::string::npos)
        job->error = kErrorZeroByte; // the C side would open another file
    return job;
}

bool runFileJob(const std::shared_ptr<FileJob> &job) {
    if (job->error == 0)
        runBlocking(job);
    setForeignError(job->error);
    return job->error == 0;
}

void setForeignError(int error) { currentThread()->foreignError = error; }

std::string failedBecause(int error, std::string text) {
    setForeignError(error);
    return text;
}

void fillBytes(void *array, std::string_view bytes) {
    auto *header = static_cast<ArrayHeader *>(array);
    auto length = static_cast<int64_t>(bytes.size());
    rt_array_reserve(array, length);
    if (length > 0)
        std::memcpy(header->data, bytes.data(), bytes.size());
    header->len = length;
}

// `array` is an empty `string[]`; every element is owned by it.
void fillStrings(void *array, const std::vector<std::string> &strings) {
    auto *header = static_cast<ArrayHeader *>(array);
    rt_array_reserve(array, static_cast<int64_t>(strings.size()));
    for (const std::string &text : strings) {
        static_cast<void **>(header->data)[header->len] = makeString(text);
        ++header->len;
    }
}

extern "C" {

// `count` bytes between two byte arrays that may be the same one (memmove). The std wrapper has
// checked both ranges.
void rt_bytes_move(void *to, int32_t toAt, void *from, int32_t fromAt, int32_t count) {
    stackHeadroom();
    if (count <= 0)
        return;
    if (compilerMutation() == 1456) // mutation 1456: the target offset is ignored
        toAt = 0;
    auto *target = static_cast<uint8_t *>(static_cast<ArrayHeader *>(to)->data) + toAt;
    auto *source = static_cast<uint8_t *>(static_cast<ArrayHeader *>(from)->data) + fromAt;
    std::memmove(target, source, static_cast<size_t>(count));
}

void *rt_ffi_error_reason() {
    stackHeadroom();
    int error = currentThread()->foreignError;
    switch (error) {
    case kErrorZeroByte:
        return makeString("the path contains a zero byte");
    case kErrorNotRegular:
        return makeString("not a regular file");
    case kErrorSameFile:
        return makeString("source and destination are the same file");
    case kErrorTooLarge:
        return makeString("too large for an array; read it in parts");
    case kErrorDotPath:
        return makeString("refusing to remove `.`, `..` or the root directory");
    case kErrorRange:
        return makeString("the offset and the size must not be negative");
    case kErrorZeroArgument:
        return makeString("the program or an argument contains a zero byte");
    case kErrorOutputTooLarge:
        return makeString("the output is too large for an array; use startProcess");
    case kErrorInputClosed:
        return makeString("the input is closed");
    case kErrorNotTerminal:
        return makeString("standard input is not a terminal");
    case kErrorVariableName:
        return makeString("a variable name must not be empty or contain `=`");
    case kErrorZeroVariable:
        return makeString("the variable contains a zero byte");
    case kErrorFileClosed:
        return makeString("the file is closed");
    case kErrorMaximum:
        return makeString("`max` must be at least 1");
    case kErrorLineTooLong:
        return makeString("the line is too long for a string");
    case kErrorPrefix:
        return makeString("the prefix contains a `/`");
    default:
        break;
    }
    char buffer[256];
    return makeString(strerror_r(error, buffer, sizeof buffer)); // the GNU form returns the text
}

} // extern "C"

} // namespace saqut::rt
