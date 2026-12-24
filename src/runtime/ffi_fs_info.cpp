// What std/fs.sqt asks the system about a path and changes there: information, permissions, times,
// links, temporary names, atomic replacement and disk space. Each is a job on the blocking pool.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/ffi_file.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

void check(FileJob &job, int result) {
    if (result != 0)
        job.error = errno;
}

// numbers in the order std/fs.sqt reads them: size, modified, mode, owner, group, kind.
// job.number 1: the link itself. `data` holds the six numbers.
void infoWork(FileJob &job) {
    struct stat status{};
    int result =
        job.number != 0 ? ::lstat(job.path.c_str(), &status) : ::stat(job.path.c_str(), &status);
    if (result != 0) {
        job.error = errno;
        return;
    }
    int64_t kind = S_ISREG(status.st_mode)   ? 0
                   : S_ISDIR(status.st_mode) ? 1
                   : S_ISLNK(status.st_mode) ? 2
                                             : 3;
    int64_t numbers[] = {status.st_size,
                         static_cast<int64_t>(status.st_mtim.tv_sec) * 1000 +
                             status.st_mtim.tv_nsec / 1000000,
                         static_cast<int64_t>(status.st_mode & 07777),
                         static_cast<int64_t>(status.st_uid),
                         static_cast<int64_t>(status.st_gid),
                         kind};
    job.data.assign(reinterpret_cast<const char *>(numbers), sizeof numbers);
}

void chmodWork(FileJob &job) {
    if (job.number < 0 || job.number > 07777) {
        job.error = EINVAL;
        return;
    }
    check(job, ::chmod(job.path.c_str(), static_cast<mode_t>(job.number)));
}

void executableWork(FileJob &job) {
    struct stat status{};
    job.number = ::stat(job.path.c_str(), &status) == 0 && S_ISREG(status.st_mode) &&
                 ::access(job.path.c_str(), X_OK) == 0;
}

// offset: milliseconds since 1970; the time of the last access stays.
void setModifiedWork(FileJob &job) {
    int64_t seconds = job.offset / 1000, rest = job.offset % 1000;
    if (rest < 0) {
        --seconds;
        rest += 1000;
    }
    timespec times[2] = {{0, UTIME_OMIT},
                         {static_cast<time_t>(seconds), static_cast<long>(rest * 1000000)}};
    check(job, ::utimensat(AT_FDCWD, job.path.c_str(), times, 0));
}

// path: what the link points to; other: the new link.
void symlinkWork(FileJob &job) { check(job, ::symlink(job.path.c_str(), job.other.c_str())); }
void hardLinkWork(FileJob &job) { check(job, ::link(job.path.c_str(), job.other.c_str())); }

void readLinkWork(FileJob &job) {
    std::string target(256, '\0');
    for (;;) {
        ssize_t length = ::readlink(job.path.c_str(), target.data(), target.size());
        if (length < 0) {
            job.error = errno;
            return;
        }
        if (static_cast<size_t>(length) < target.size()) {
            target.resize(static_cast<size_t>(length));
            job.names.push_back(std::move(target));
            return;
        }
        target.resize(target.size() * 2);
    }
}

void realPathWork(FileJob &job) {
    char *found = ::realpath(job.path.c_str(), nullptr);
    if (found == nullptr) {
        job.error = errno;
        return;
    }
    job.names.emplace_back(found);
    std::free(found);
}

void mkdirAllWork(FileJob &job) {
    std::error_code error;
    std::filesystem::create_directories(job.path, error);
    job.error = error.value();
    struct stat status{};
    if (job.error == 0 && ::stat(job.path.c_str(), &status) == 0 && !S_ISDIR(status.st_mode))
        job.error = EEXIST;
}

// path: the prefix of the name; number 1: a directory. names <- the new path.
void temporaryWork(FileJob &job) {
    if (job.path.find('/') != std::string::npos) {
        job.error = kErrorPrefix;
        return;
    }
    const char *configured = std::getenv("TMPDIR");
    std::string name = configured != nullptr && *configured != '\0' ? configured : "/tmp";
    name += "/" + job.path + "XXXXXX";
    if (job.number != 0) {
        if (::mkdtemp(name.data()) == nullptr)
            job.error = errno;
    } else {
        int descriptor = ::mkostemp(name.data(), O_CLOEXEC);
        if (descriptor < 0)
            job.error = errno;
        else
            ::close(descriptor);
    }
    if (job.error == 0)
        job.names.push_back(std::move(name));
}

// The content goes to a new file beside the target, which then takes its name: a reader sees the
// old content or the new one, never half. A symbolic link is followed, as `writeFile` does.
void writeAtomicWork(FileJob &job) {
    std::string target = job.path;
    struct stat status{};
    bool exists = ::lstat(target.c_str(), &status) == 0;
    // mutation 944: the link itself is replaced, not the file it leads to
    if (exists && S_ISLNK(status.st_mode) && compilerMutation() != 944) {
        char *found = ::realpath(target.c_str(), nullptr);
        if (found == nullptr) {
            job.error = errno;
            return;
        }
        target = found;
        std::free(found);
        exists = ::stat(target.c_str(), &status) == 0;
    } else if (!exists && errno != ENOENT) {
        job.error = errno;
        return;
    }
    if (exists && !S_ISREG(status.st_mode) && !S_ISLNK(status.st_mode)) {
        job.error = S_ISDIR(status.st_mode) ? EISDIR : kErrorNotRegular;
        return;
    }
    if (target.empty() || target.back() == '/') {
        job.error = target.empty() ? ENOENT : EISDIR;
        return;
    }
    size_t slash = target.rfind('/');
    std::string directory = slash == std::string::npos ? "." : target.substr(0, slash + 1);
    std::string temporary;
    int descriptor = -1;
    while (descriptor < 0) {
        uint64_t random = 0;
        if (::getrandom(&random, sizeof random, 0) != sizeof random) {
            job.error = errno;
            return;
        }
        char name[32];
        std::snprintf(name, sizeof name, ".saqut-%016llx", static_cast<unsigned long long>(random));
        temporary = slash == std::string::npos ? name : directory + name;
        // a new file gets what the umask leaves; a replacement is private until its mode is set
        descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                            exists ? 0600 : 0666);
        if (descriptor < 0 && errno != EEXIST) {
            job.error = errno;
            return;
        }
    }
    if (exists) {
        // only the owner of the system may give a file away: otherwise the owner changes
        [[maybe_unused]] int owned = ::fchown(descriptor, status.st_uid, status.st_gid);
        // mutation 942: the permissions of the replaced file are lost
        if (compilerMutation() != 942 && ::fchmod(descriptor, status.st_mode & 07777) != 0)
            job.error = errno;
    }
    if (job.error == 0)
        job.error = writeAll(descriptor, job.data.data(), job.data.size());
    if (job.error == 0 && ::fsync(descriptor) != 0)
        job.error = errno;
    if (::close(descriptor) != 0 && job.error == 0 && errno != EINTR)
        job.error = errno;
    if (job.error == 0 && ::rename(temporary.c_str(), target.c_str()) != 0)
        job.error = errno;
    if (job.error != 0) {
        ::unlink(temporary.c_str());
        return;
    }
    File parent(directory, O_RDONLY | O_DIRECTORY); // so that the new name survives a power cut
    if (parent.open())
        ::fsync(parent.descriptor);
}

void spaceWork(FileJob &job) {
    struct statvfs status{};
    if (::statvfs(job.path.c_str(), &status) != 0) {
        job.error = errno;
        return;
    }
    int64_t numbers[] = {static_cast<int64_t>(status.f_blocks * status.f_frsize),
                         static_cast<int64_t>(status.f_bavail * status.f_frsize)};
    job.data.assign(reinterpret_cast<const char *>(numbers), sizeof numbers);
}

// Fills the empty `long[]` with the numbers a job left in `data`.
bool numbersInto(const std::shared_ptr<FileJob> &job, void *into) {
    if (!runFileJob(job))
        return false;
    auto *array = static_cast<ArrayHeader *>(into);
    auto count = static_cast<int64_t>(job->data.size() / sizeof(int64_t));
    rt_array_reserve(into, count);
    std::memcpy(array->data, job->data.data(), job->data.size());
    array->len = count;
    return true;
}

// Fills the empty `string[]` with the one name a job found.
bool nameInto(const std::shared_ptr<FileJob> &job, void *into) {
    if (!runFileJob(job))
        return false;
    fillStrings(into, job->names);
    return true;
}

std::shared_ptr<FileJob> twoPaths(const void *path, const void *other, void (*work)(FileJob &)) {
    auto job = fileJob(path, work);
    job->other = stringBytes(other);
    if (job->other.find('\0') != std::string::npos)
        job->error = kErrorZeroByte;
    return job;
}

} // namespace

extern "C" {

bool rt_fs_info(void *path, int32_t ofLink, void *into) {
    stackHeadroom();
    auto job = fileJob(path, infoWork);
    job->number = ofLink;
    return numbersInto(job, into);
}

bool rt_fs_chmod(void *path, int32_t mode) {
    stackHeadroom();
    auto job = fileJob(path, chmodWork);
    job->number = mode;
    return runFileJob(job);
}

bool rt_fs_executable(void *path) {
    stackHeadroom();
    auto job = fileJob(path, executableWork);
    return runFileJob(job) && job->number != 0;
}

bool rt_fs_set_modified(void *path, int64_t milliseconds) {
    stackHeadroom();
    auto job = fileJob(path, setModifiedWork);
    job->offset = milliseconds;
    return runFileJob(job);
}

bool rt_fs_symlink(void *target, void *path) {
    stackHeadroom();
    return runFileJob(twoPaths(target, path, symlinkWork));
}

bool rt_fs_hard_link(void *target, void *path) {
    stackHeadroom();
    return runFileJob(twoPaths(target, path, hardLinkWork));
}

bool rt_fs_read_link(void *path, void *into) {
    stackHeadroom();
    return nameInto(fileJob(path, readLinkWork), into);
}

bool rt_fs_real_path(void *path, void *into) {
    stackHeadroom();
    return nameInto(fileJob(path, realPathWork), into);
}

bool rt_fs_mkdir_all(void *path) {
    stackHeadroom();
    return runFileJob(fileJob(path, mkdirAllWork));
}

bool rt_fs_temporary(void *prefix, int32_t isDirectory, void *into) {
    stackHeadroom();
    auto job = fileJob(prefix, temporaryWork);
    job->number = isDirectory;
    return nameInto(job, into);
}

bool rt_fs_write_atomic(void *path, void *data) {
    stackHeadroom();
    auto job = fileJob(path, writeAtomicWork);
    auto *bytes = static_cast<ArrayHeader *>(data);
    if (bytes->len > 0) // a copy: another thread of the group may change the array meanwhile
        job->data.assign(static_cast<const char *>(bytes->data), static_cast<size_t>(bytes->len));
    return runFileJob(job);
}

bool rt_fs_disk_space(void *path, void *into) {
    stackHeadroom();
    return numbersInto(fileJob(path, spaceWork), into);
}

} // extern "C"

} // namespace saqut::rt
