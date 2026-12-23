// The file system jobs that change something (ffi.h). They run on pool threads.
#include "runtime/ffi.h"
#include "runtime/ffi_file.h"
#include "support/CompilerMutation.h"

#include <cstdio>
#include <filesystem>
#include <sys/stat.h>
#include <vector>

namespace saqut::rt {

namespace {

// Only files and devices such as /dev/null are written: a FIFO or a socket would make the pool
// thread wait for somebody else.
bool writable(FileJob &job, const File &file, struct stat &status) {
    if (!file.open() || ::fstat(file.descriptor, &status) != 0) {
        job.error = errno;
        return false;
    }
    if (S_ISFIFO(status.st_mode) || S_ISSOCK(status.st_mode))
        job.error = kErrorNotRegular;
    return job.error == 0;
}

// From the descriptor of `from` to its end into `to`; 0 or the errno.
int copyBytes(int from, int to) {
    std::vector<char> buffer(1 << 16);
    for (;;) {
        ssize_t got = readSome(from, buffer.data(), buffer.size());
        if (got <= 0)
            return got < 0 ? errno : 0;
        if (int error = writeAll(to, buffer.data(), static_cast<size_t>(got)))
            return error;
    }
}

void check(FileJob &job, int result) {
    if (result != 0)
        job.error = errno;
}

} // namespace

void writeWork(FileJob &job) {
    int flags = O_WRONLY | O_CREAT;
    if (job.number == 0)
        flags |= O_TRUNC;
    else if (job.number == 1)
        flags |= O_APPEND;
    else if (compilerMutation() != 345) // mutation 345: createFile takes an existing file
        flags |= O_EXCL;
    File file(job.path, flags);
    struct stat status{};
    if (!writable(job, file, status))
        return;
    job.error = writeAll(file.descriptor, job.data.data(), job.data.size());
    int closed = file.close();
    if (job.error == 0)
        job.error = closed;
}

// The destination is emptied only after it is known to be another file than the source.
void copyWork(FileJob &job) {
    File from(job.path, O_RDONLY);
    struct stat source{}, target{};
    if (!from.open() || ::fstat(from.descriptor, &source) != 0) {
        job.error = errno;
        return;
    }
    if (!S_ISREG(source.st_mode)) {
        job.error = S_ISDIR(source.st_mode) ? EISDIR : kErrorNotRegular;
        return;
    }
    File to(job.other, O_WRONLY | O_CREAT, source.st_mode & 0777);
    if (!writable(job, to, target))
        return;
    if (source.st_dev == target.st_dev && source.st_ino == target.st_ino &&
        compilerMutation() != 346) { // mutation 346: a copy onto itself empties the file
        job.error = kErrorSameFile;
        return;
    }
    if (S_ISREG(target.st_mode) && ::ftruncate(to.descriptor, 0) != 0) {
        job.error = errno;
        return;
    }
    job.error = copyBytes(from.descriptor, to.descriptor);
    int closed = to.close();
    if (job.error == 0)
        job.error = closed;
}

void renameWork(FileJob &job) { check(job, std::rename(job.path.c_str(), job.other.c_str())); }

void removeWork(FileJob &job) { check(job, ::unlink(job.path.c_str())); }

void mkdirWork(FileJob &job) { check(job, ::mkdir(job.path.c_str(), 0777)); }

void rmdirWork(FileJob &job) { check(job, ::rmdir(job.path.c_str())); }

// The link itself, never what it points to (std::filesystem::remove_all does not follow links).
void removeAllWork(FileJob &job) {
    namespace fs = std::filesystem;
    size_t end = job.path.find_last_not_of('/');
    std::string trimmed = job.path.substr(0, end == std::string::npos ? 0 : end + 1);
    std::string last = trimmed.substr(trimmed.rfind('/') + 1);
    if (!job.path.empty() && (trimmed.empty() || last == "." || last == "..")) {
        job.error = kErrorDotPath;
        return;
    }
    // without the trailing slashes: "link/" would be the directory behind the link
    struct stat status{};
    if (::lstat(trimmed.c_str(), &status) != 0) {
        job.error = errno;
        return;
    }
    std::error_code error;
    fs::remove_all(trimmed, error);
    job.error = error.value();
}

} // namespace saqut::rt
