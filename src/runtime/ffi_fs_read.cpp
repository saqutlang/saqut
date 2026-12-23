// The file system jobs that only look (ffi.h). They run on pool threads.
#include "runtime/ffi.h"
#include "runtime/ffi_file.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <filesystem>
#include <sys/stat.h>

namespace saqut::rt {

namespace {

bool statOf(FileJob &job, struct stat &status) {
    if (::stat(job.path.c_str(), &status) == 0)
        return true;
    job.error = errno;
    return false;
}

struct Directory {
    DIR *handle;
    explicit Directory(const std::string &path) : handle(::opendir(path.c_str())) {}
    Directory(const Directory &) = delete;
    Directory &operator=(const Directory &) = delete;
    ~Directory() {
        if (handle != nullptr)
            ::closedir(handle);
    }
    // The next entry other than `.` and `..`; null at the end (`errno` 0) or on an error.
    const char *next() {
        errno = 0;
        while (const dirent *entry = ::readdir(handle))
            if (std::strcmp(entry->d_name, ".") != 0 && std::strcmp(entry->d_name, "..") != 0)
                return entry->d_name;
        return nullptr;
    }
};

// Reads to the end or to `limit` bytes. The size `stat` reports is only a hint: a file of /proc
// says 0, and a file may grow while it is read.
void readUpTo(FileJob &job, int descriptor, int64_t hint, int64_t limit) {
    size_t filled = 0;
    job.data.resize(static_cast<size_t>(std::min(hint + 1, limit)));
    while (static_cast<int64_t>(filled) < limit) {
        if (filled == job.data.size()) {
            if (compilerMutation() == 343) // mutation 343: the size of `stat` is believed
                break;
            job.data.resize(std::min(static_cast<size_t>(limit), filled * 2 + 4096));
        }
        ssize_t got = readSome(descriptor, job.data.data() + filled, job.data.size() - filled);
        if (got < 0)
            job.error = errno;
        if (got <= 0)
            break;
        filled += static_cast<size_t>(got);
    }
    job.data.resize(filled);
}

} // namespace

void readWork(FileJob &job) {
    File file(job.path, O_RDONLY);
    struct stat status{};
    if (!file.open() || ::fstat(file.descriptor, &status) != 0) {
        job.error = errno;
        return;
    }
    if (!S_ISREG(status.st_mode)) {
        job.error = S_ISDIR(status.st_mode) ? EISDIR : kErrorNotRegular;
        return;
    }
    if (job.offset > 0 && ::lseek(file.descriptor, job.offset, SEEK_SET) < 0) {
        job.error = errno;
        return;
    }
    int64_t rest = std::max<int64_t>(status.st_size - job.offset, 0);
    int64_t limit = job.size < 0 ? kMaxArrayLength + 1 : job.size;
    if (job.size < 0 && rest > kMaxArrayLength) {
        job.error = kErrorTooLarge;
        return;
    }
    readUpTo(job, file.descriptor, std::min(rest, limit), limit);
    if (job.error == 0 && static_cast<int64_t>(job.data.size()) > kMaxArrayLength)
        job.error = kErrorTooLarge;
}

void kindWork(FileJob &job) {
    struct stat status{};
    if (::stat(job.path.c_str(), &status) == 0)
        job.number = S_ISREG(status.st_mode) ? 1 : S_ISDIR(status.st_mode) ? 2 : 3;
}

void sizeWork(FileJob &job) {
    struct stat status{};
    if (!statOf(job, status))
        return;
    if (S_ISDIR(status.st_mode))
        job.error = EISDIR;
    job.number = status.st_size;
}

void timeWork(FileJob &job) {
    struct stat status{};
    if (statOf(job, status))
        job.number =
            static_cast<int64_t>(status.st_mtim.tv_sec) * 1000 + status.st_mtim.tv_nsec / 1000000;
}

void emptyWork(FileJob &job) {
    struct stat status{};
    if (!statOf(job, status))
        return;
    if (!S_ISDIR(status.st_mode)) {
        job.number = status.st_size == 0;
        return;
    }
    Directory directory(job.path);
    if (directory.handle == nullptr) {
        job.error = errno;
        return;
    }
    job.number = directory.next() == nullptr;
    job.error = errno;
}

void listWork(FileJob &job) {
    Directory directory(job.path);
    if (directory.handle == nullptr) {
        job.error = errno;
        return;
    }
    while (const char *name = directory.next())
        job.names.emplace_back(name);
    job.error = errno;
    if (compilerMutation() != 344) // mutation 344: the order of the directory
        std::sort(job.names.begin(), job.names.end());
}

// Symbolic links are listed and not entered; a directory below that may not be read is skipped.
void walkWork(FileJob &job) {
    namespace fs = std::filesystem;
    if (Directory root(job.path); root.handle == nullptr) {
        job.error = errno;
        return;
    }
    std::error_code error;
    fs::recursive_directory_iterator entry(job.path, fs::directory_options::skip_permission_denied,
                                           error);
    for (; !error && entry != fs::recursive_directory_iterator(); entry.increment(error))
        job.names.push_back(entry->path().string());
    job.error = error.value();
    std::sort(job.names.begin(), job.names.end());
}

} // namespace saqut::rt
