// `File` of std/fs.sqt: a table of open files and the operations on them. Every operation is a job
// on the blocking pool that holds the lock of its file, so two threads can use one file and `close`
// cannot pull the descriptor away under another operation. A number is never used again: a copy of
// a closed `File` gets an error instead of reaching a file opened later.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/abandon.h"
#include "runtime/ffi.h"
#include "runtime/ffi_file.h"
#include "runtime/heap.h"
#include "runtime/resources.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <mutex>
#include <sys/file.h>
#include <sys/stat.h>
#include <unordered_map>

namespace saqut::rt {

struct OpenFile {
    std::mutex lock;
    int descriptor = -1;    // -1: closed
    bool abandoned = false; // the thread that was opening it died
    // What `readLine` has read ahead: [start, size) is not handed out yet, so the offset of the
    // descriptor is this many bytes beyond the position the program sees.
    std::string buffer;
    size_t start = 0;

    ~OpenFile() {
        if (descriptor >= 0)
            ::close(descriptor);
    }
    size_t buffered() const { return buffer.size() - start; }
    void drop() {
        buffer.clear();
        start = 0;
    }
    // Puts the descriptor where the program is and forgets what was read ahead; 0 or the errno.
    int rewind() {
        // mutation 941: what was read ahead stays counted as read
        if (buffered() > 0 && compilerMutation() != 941 &&
            ::lseek(descriptor, -static_cast<off_t>(buffered()), SEEK_CUR) < 0)
            return errno;
        drop();
        return 0;
    }
};

namespace {

constexpr size_t kReadChunk = 16 * 1024;
enum OpenMode { kForReading = 0, kForWriting = 1, kForAppending = 2, kForUpdate = 3 };
enum Control { kPosition = 0, kSeek = 1, kTruncate = 2, kSync = 3, kTryLock = 4, kUnlock = 5 };

struct FileTable {
    std::mutex lock;
    std::unordered_map<int64_t, std::shared_ptr<OpenFile>> files;
    int64_t last = 0;
};
FileTable &table() { // never destroyed: other threads may still use it while the program ends
    static FileTable *instance = new FileTable();
    return *instance;
}

int64_t addFile(const std::shared_ptr<OpenFile> &file) {
    std::lock_guard<std::mutex> lock(table().lock);
    int64_t id = ++table().last;
    if (compilerMutation() == 940) // mutation 940: the number of a closed file is used again
        for (id = 1; table().files.count(id) != 0;)
            ++id;
    table().files[id] = file;
    return id;
}

std::shared_ptr<OpenFile> findFile(int64_t id) {
    std::lock_guard<std::mutex> lock(table().lock);
    auto found = table().files.find(id);
    return found == table().files.end() ? nullptr : found->second;
}

// FIFOs and sockets would make a pool thread wait for somebody else; a directory has no bytes.
void openWork(FileJob &job) {
    static constexpr int kFlags[] = {O_RDONLY, O_WRONLY | O_CREAT | O_TRUNC,
                                     O_WRONLY | O_CREAT | O_APPEND, O_RDWR};
    int flags = kFlags[job.number] | O_NONBLOCK;
    if (compilerMutation() != 945) // mutation 945: a child process inherits the file
        flags |= O_CLOEXEC;
    int descriptor;
    do
        descriptor = ::open(job.path.c_str(), flags, 0666);
    while (descriptor < 0 && errno == EINTR);
    if (descriptor < 0) {
        job.error = errno;
        return;
    }
    {
        std::lock_guard<std::mutex> lock(job.file->lock);
        // mutation 1024: a job that ends after its thread died keeps the file open
        if (job.file->abandoned && compilerMutation() != 1024) {
            ::close(descriptor);
            return;
        }
        job.file->descriptor = descriptor;
    }
    struct stat status{};
    if (::fstat(descriptor, &status) != 0)
        job.error = errno;
    else if (S_ISDIR(status.st_mode))
        job.error = EISDIR;
    else if (S_ISFIFO(status.st_mode) || S_ISSOCK(status.st_mode))
        job.error = kErrorNotRegular;
}

// The open that is under way on the pool: whichever of the job and the dying thread comes second
// closes the descriptor.
struct OpeningFile : Abandonable {
    explicit OpeningFile(std::shared_ptr<OpenFile> file) : file(std::move(file)) {}
    void abandon() override {
        std::lock_guard<std::mutex> lock(file->lock);
        file->abandoned = true;
        if (file->descriptor >= 0)
            ::close(file->descriptor);
        file->descriptor = -1;
    }
    const std::shared_ptr<OpenFile> file;
};

// At most `size` bytes: what was read ahead first, then the file until `size` or its end.
void readWorkOfFile(FileJob &job) {
    OpenFile &file = *job.file;
    size_t wanted = static_cast<size_t>(job.size);
    size_t held = std::min(wanted, file.buffered());
    job.data.assign(file.buffer, file.start, held);
    file.start += held;
    while (job.data.size() < wanted) {
        size_t filled = job.data.size();
        size_t part = std::min(wanted - filled, std::max(filled, kReadChunk));
        job.data.resize(filled + part);
        ssize_t got = readSome(file.descriptor, job.data.data() + filled, part);
        int error = got < 0 ? errno : 0;
        job.data.resize(filled + static_cast<size_t>(std::max<ssize_t>(got, 0)));
        if (got <= 0) {
            if (job.data.empty())
                job.error = error;
            return;
        }
    }
}

// number <- 0 a line (without its `\n`) in `data`, 1 the end of the file.
void lineWork(FileJob &job) {
    OpenFile &file = *job.file;
    size_t scanned = file.start;
    for (;;) {
        size_t newline = file.buffer.find('\n', scanned);
        size_t length = (newline == std::string::npos ? file.buffer.size() : newline) - file.start;
        if (length > static_cast<size_t>(kMaxArrayLength)) {
            job.error = kErrorLineTooLong;
            return;
        }
        if (newline != std::string::npos) {
            job.data.assign(file.buffer, file.start, length);
            file.start = newline + 1;
            return;
        }
        file.buffer.erase(0, file.start);
        file.start = 0;
        scanned = file.buffer.size();
        file.buffer.resize(scanned + kReadChunk);
        ssize_t got = readSome(file.descriptor, file.buffer.data() + scanned, kReadChunk);
        int error = got < 0 ? errno : 0;
        file.buffer.resize(scanned + static_cast<size_t>(std::max<ssize_t>(got, 0)));
        if (error != 0) {
            job.error = error;
            return;
        }
        if (got == 0) { // a last line without `\n` is a line
            job.data = file.buffer;
            job.number = file.buffer.empty();
            file.drop();
            return;
        }
    }
}

void writeWorkOfFile(FileJob &job) {
    job.error = job.file->rewind();
    if (job.error == 0)
        job.error = writeAll(job.file->descriptor, job.data.data(), job.data.size());
}

// number: the operation in, the answer out; offset: its argument.
void controlWork(FileJob &job) {
    OpenFile &file = *job.file;
    int descriptor = file.descriptor;
    off_t result = 0;
    const int64_t what = job.number;
    switch (what) {
    case kPosition:
        result = ::lseek(descriptor, 0, SEEK_CUR);
        if (result >= 0)
            result -= static_cast<off_t>(file.buffered());
        break;
    case kSeek:
        result = ::lseek(descriptor, job.offset, SEEK_SET);
        if (result >= 0)
            file.drop();
        break;
    case kTruncate:
        if ((job.error = file.rewind()) == 0)
            result = ::ftruncate(descriptor, job.offset);
        break;
    case kSync:
        result = ::fsync(descriptor);
        break;
    case kTryLock:
        result = ::flock(descriptor, LOCK_EX | LOCK_NB);
        if (result < 0 && errno == EWOULDBLOCK) {
            job.number = 0;
            return;
        }
        if (compilerMutation() == 943) // mutation 943: the lock is not kept
            ::flock(descriptor, LOCK_UN);
        break;
    default:
        result = ::flock(descriptor, LOCK_UN);
        break;
    }
    if (result < 0)
        job.error = errno;
    else if (what == kPosition)
        job.number = result;
    else
        job.number = what == kTryLock ? 1 : 0;
}

bool runOnFile(int64_t id, const std::shared_ptr<FileJob> &job) {
    job->file = findFile(id);
    if (!job->file)
        job->error = kErrorFileClosed;
    return runFileJob(job);
}

template <void (*Work)(FileJob &)> void locked(FileJob &job) {
    std::lock_guard<std::mutex> lock(job.file->lock);
    if (job.file->descriptor < 0)
        job.error = kErrorFileClosed;
    else
        Work(job);
}

std::shared_ptr<FileJob> operation(void (*work)(FileJob &)) {
    auto job = std::make_shared<FileJob>();
    job->work = work;
    return job;
}

void closeWork(FileJob &job) {
    std::lock_guard<std::mutex> lock(job.file->lock);
    if (job.file->descriptor >= 0)
        ::close(job.file->descriptor);
    job.file->descriptor = -1;
    job.file->drop();
}

} // namespace

extern "C" {

// The number of the opened file, -1 on an error.
int64_t rt_fs_open(void *path, int32_t mode) {
    stackHeadroom();
    auto job = fileJob(path, openWork);
    job->number = mode;
    job->file = std::make_shared<OpenFile>();
    AbandonGuard guard(std::make_shared<OpeningFile>(job->file));
    if (!runFileJob(job))
        return -1;
    int64_t id = addFile(job->file);
    resourceOpened(rt_fs_file_close, id);
    return id;
}

bool rt_fs_file_read(int64_t id, int32_t maximum, void *into) {
    stackHeadroom();
    auto job = operation(locked<readWorkOfFile>);
    job->size = maximum;
    if (maximum < 1) {
        setForeignError(kErrorMaximum);
        return false;
    }
    if (!runOnFile(id, job))
        return false;
    fillBytes(into, job->data);
    return true;
}

// 0: a line, 1: the end of the file, 2: an error.
int32_t rt_fs_file_line(int64_t id, void *into) {
    stackHeadroom();
    auto job = operation(locked<lineWork>);
    if (!runOnFile(id, job))
        return 2;
    if (job->number != 0)
        return 1;
    fillBytes(into, job->data);
    return 0;
}

bool rt_fs_file_write(int64_t id, void *data) {
    stackHeadroom();
    auto job = operation(locked<writeWorkOfFile>);
    auto *bytes = static_cast<ArrayHeader *>(data);
    if (bytes->len > 0) // a copy: another thread of the group may change the array meanwhile
        job->data.assign(static_cast<const char *>(bytes->data), static_cast<size_t>(bytes->len));
    return runOnFile(id, job);
}

// The answer (not negative), or -1 on an error.
int64_t rt_fs_file_control(int64_t id, int32_t what, int64_t argument) {
    stackHeadroom();
    auto job = operation(locked<controlWork>);
    job->number = what;
    job->offset = argument;
    if (argument < 0) {
        setForeignError(kErrorRange);
        return -1;
    }
    return runOnFile(id, job) ? job->number : -1;
}

void rt_fs_file_close(int64_t id) {
    stackHeadroom();
    auto job = operation(closeWork);
    {
        std::lock_guard<std::mutex> lock(table().lock);
        auto found = table().files.find(id);
        if (found == table().files.end())
            return;
        job->file = found->second;
        table().files.erase(found);
    }
    resourceForget(rt_fs_file_close, id);
    runFileJob(job);
}

} // extern "C"

} // namespace saqut::rt
