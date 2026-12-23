// The foreign functions of std/fs.sqt. Each copies its arguments into a job, runs it on the pool
// and hands the answer over (ffi.h).
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/rt.h"

#include <cstring>

namespace saqut::rt {

namespace {

bool runOnPath(const void *path, void (*work)(FileJob &)) {
    return runFileJob(fileJob(path, work));
}

bool runOnPaths(const void *from, const void *to, void (*work)(FileJob &)) {
    auto job = fileJob(from, work);
    job->other = stringBytes(to);
    if (job->other.find('\0') != std::string::npos)
        job->error = kErrorZeroByte;
    return runFileJob(job);
}

// The number a job found, or `failed`.
int64_t numberOf(const void *path, void (*work)(FileJob &), int64_t failed) {
    auto job = fileJob(path, work);
    return runFileJob(job) ? job->number : failed;
}

bool namesInto(const void *path, void (*work)(FileJob &), void *into) {
    auto job = fileJob(path, work);
    if (!runFileJob(job))
        return false;
    fillStrings(into, job->names);
    return true;
}

} // namespace

extern "C" {

// `size` -1: to the end.
bool rt_fs_read(void *path, int64_t offset, int64_t size, void *into) {
    stackHeadroom();
    auto job = fileJob(path, readWork);
    job->offset = offset;
    job->size = size;
    if (offset < 0 || size < -1)
        job->error = kErrorRange;
    if (!runFileJob(job))
        return false;
    fillBytes(into, job->data);
    return true;
}

bool rt_fs_write(void *path, void *data, int32_t mode) {
    stackHeadroom();
    auto job = fileJob(path, writeWork);
    auto *bytes = static_cast<ArrayHeader *>(data);
    if (bytes->len > 0) // a copy: another thread of the group may change the array meanwhile
        job->data.assign(static_cast<const char *>(bytes->data), static_cast<size_t>(bytes->len));
    job->number = mode;
    return runFileJob(job);
}

int32_t rt_fs_kind(void *path) {
    stackHeadroom();
    return static_cast<int32_t>(numberOf(path, kindWork, 0));
}

int64_t rt_fs_size(void *path) {
    stackHeadroom();
    return numberOf(path, sizeWork, -1);
}

bool rt_fs_modified(void *path, void *into) {
    stackHeadroom();
    auto job = fileJob(path, timeWork);
    if (!runFileJob(job))
        return false;
    auto *array = static_cast<ArrayHeader *>(into);
    rt_array_reserve(into, 1);
    std::memcpy(array->data, &job->number, sizeof job->number);
    array->len = 1;
    return true;
}

int32_t rt_fs_empty(void *path) {
    stackHeadroom();
    return static_cast<int32_t>(numberOf(path, emptyWork, -1));
}

bool rt_fs_list(void *path, void *into) {
    stackHeadroom();
    return namesInto(path, listWork, into);
}

bool rt_fs_walk(void *path, void *into) {
    stackHeadroom();
    return namesInto(path, walkWork, into);
}

bool rt_fs_copy(void *from, void *to) {
    stackHeadroom();
    return runOnPaths(from, to, copyWork);
}

bool rt_fs_rename(void *from, void *to) {
    stackHeadroom();
    return runOnPaths(from, to, renameWork);
}

bool rt_fs_remove(void *path) {
    stackHeadroom();
    return runOnPath(path, removeWork);
}

bool rt_fs_mkdir(void *path) {
    stackHeadroom();
    return runOnPath(path, mkdirWork);
}

bool rt_fs_rmdir(void *path) {
    stackHeadroom();
    return runOnPath(path, rmdirWork);
}

bool rt_fs_remove_all(void *path) {
    stackHeadroom();
    return runOnPath(path, removeAllWork);
}

} // extern "C"

} // namespace saqut::rt
