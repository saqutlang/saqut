// What the bodies of the std modules' foreign functions share (DECISIONS.md K-129, K-132). A body
//  - copies what it needs out of its borrowed arguments, before anything can park the thread;
//  - runs file system calls on the blocking pool (a job: C++ memory only);
//  - builds the results on the green thread, when every file is closed again (an allocation may
//    end the thread);
//  - leaves why it failed in the thread record: `rt_ffi_error_reason` gives the text, and the
//    std wrapper adds the operation and the path.
#pragma once

#include "runtime/blocking.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace saqut::rt {

// An error is an `errno` value (positive) or one of these.
inline constexpr int kErrorZeroByte = -1;
inline constexpr int kErrorNotRegular = -2;
inline constexpr int kErrorSameFile = -3;
inline constexpr int kErrorTooLarge = -4;
inline constexpr int kErrorDotPath = -5;
inline constexpr int kErrorRange = -6;
inline constexpr int kErrorZeroArgument = -7;
inline constexpr int kErrorOutputTooLarge = -8;
inline constexpr int kErrorInputClosed = -9;
inline constexpr int kErrorNotTerminal = -10;
inline constexpr int kErrorVariableName = -11;
inline constexpr int kErrorZeroVariable = -12;
inline constexpr int kErrorTimedOut = -13; // the std wrapper writes the text, it knows the time
inline constexpr int kErrorFileClosed = -14;
inline constexpr int kErrorMaximum = -15;
inline constexpr int kErrorLineTooLong = -16;
inline constexpr int kErrorPrefix = -17;
// The reasons of `net` and `http`, which write their own text: only the ErrorType comes from
// these (error_codes.cpp).
inline constexpr int kErrorClosed = -18;
inline constexpr int kErrorArgument = -19;
inline constexpr int kErrorNoHost = -20;
inline constexpr int kErrorData = -21;

// The longest array the language can index (`.length` is an `int`).
inline constexpr int64_t kMaxArrayLength = INT32_MAX;

struct OpenFile; // ffi_fs_file.cpp

// One file operation: its inputs, the function that does it and what it found.
struct FileJob final : BlockingJob {
    std::string path, other, data;
    std::vector<std::string> names;
    int64_t offset = 0, size = -1; // -1: to the end
    int64_t number = 0;            // the mode on the way in, the answer on the way out
    int error = 0;
    std::shared_ptr<OpenFile> file; // the operations of `File`
    void (*work)(FileJob &) = nullptr;
    void run() override;
};

// A job for `path`; `error` is already set when the path holds a zero byte.
std::shared_ptr<FileJob> fileJob(const void *path, void (*work)(FileJob &));
// Runs it on the pool unless it has failed already; true on success.
bool runFileJob(const std::shared_ptr<FileJob> &job);
void setForeignError(int error);
// Sets the reason and returns `text`: `why = failedBecause(kErrorClosed, "...")`.
std::string failedBecause(int error, std::string text);
void fillBytes(void *array, std::string_view bytes);
void fillStrings(void *array, const std::vector<std::string> &strings);

// The work of the jobs (ffi_fs_read.cpp, ffi_fs_change.cpp).
void readWork(FileJob &job);   // data <- bytes [offset, offset + size) of `path`
void kindWork(FileJob &job);   // number <- 0 nothing, 1 file, 2 directory, 3 something else
void sizeWork(FileJob &job);   // number
void timeWork(FileJob &job);   // number <- last change, Unix milliseconds
void emptyWork(FileJob &job);  // number <- 0 or 1
void listWork(FileJob &job);   // names <- entries of the directory, sorted
void walkWork(FileJob &job);   // names <- paths of everything below it, sorted
void writeWork(FileJob &job);  // data; number: 0 replace, 1 append, 2 create a new file
void copyWork(FileJob &job);   // path -> other
void renameWork(FileJob &job); // path -> other
void removeWork(FileJob &job);
void mkdirWork(FileJob &job);
void rmdirWork(FileJob &job);
void removeAllWork(FileJob &job);

} // namespace saqut::rt
