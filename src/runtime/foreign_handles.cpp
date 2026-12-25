// The table behind foreign_handles.h.
#include "runtime/foreign_handles.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/isolate.h"
#include "runtime/resources.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace saqut::rt {

namespace {

using Closer = void (*)(int64_t id);

struct Open {
    int64_t pointer = 0;
    int32_t type = 0;
    bool listed = false;   // with the thread that owns it
    bool closing = false;  // its closer is running
    bool borrowed = false; // C's own: never closed here
};

struct Table {
    std::mutex lock; // a leaf: nothing is called while it is held
    std::unordered_map<int64_t, Open> open;
    std::map<std::pair<int64_t, int32_t>, int64_t> pointers; // (C pointer, type) -> number
    std::unordered_map<int32_t, Closer> closers;             // by type
    int64_t last = 0;
};

// A handle that C keeps (`borrowed`, or a type that nothing can end) has no entry, or a program
// that sees many addresses would grow without end: its number carries the pointer and the type.
// `last` never gets as far as the tag. A pointer or a type that does not fit goes into the table.
constexpr int64_t kKept = int64_t{1} << 62;
constexpr int kAddressBits = 47;
constexpr int64_t kAddressMask = (int64_t{1} << kAddressBits) - 1;
constexpr int32_t kKeptTypes = 1 << (62 - kAddressBits);

bool fitsInNumber(int64_t pointer, int32_t type) {
    // mutation 1125: every pointer is taken to fit
    return compilerMutation() == 1125 || ((pointer & ~kAddressMask) == 0 && type < kKeptTypes);
}

Table &table() { // never destroyed: other threads may still use it while the program ends
    static Table *instance = new Table();
    return *instance;
}

// Under the lock. From here on C may give the address out again, to a new handle. A later
// handle's record for the same address stays.
void freeAddress(Table &all, int64_t id, const Open &open) {
    auto record = all.pointers.find({open.pointer, open.type});
    if (record != all.pointers.end() && record->second == id)
        all.pointers.erase(record);
}

// Under the lock.
void erase(Table &all, int64_t id) {
    auto found = all.open.find(id);
    if (found == all.open.end())
        return;
    freeAddress(all, id, found->second);
    all.open.erase(found);
}

// Under the lock. The closer of `open` starts: the handle stays usable for the calls inside it, its
// address is free already (the closer may give it back to C long before it returns).
void startClosing(Table &all, int64_t id, Open &open) {
    open.closing = true;
    // mutation 1087: the address stays taken until the closer has returned
    if (compilerMutation() != 1087)
        freeAddress(all, id, open);
}

struct Found {
    int64_t id = 0;       // the number in the table, or the one that carries the pointer
    Open *open = nullptr; // null for a handle without an entry
    int64_t pointer = 0;
    bool borrowed = false;
    bool live = false;
};

// Under the lock. A number that carries its pointer means the owned handle of that address and
// type when there is one: C has handed it over since.
Found find(Table &all, int64_t id) {
    if ((id & kKept) != 0 && id > 0) {
        int64_t pointer = id & kAddressMask;
        auto type = static_cast<int32_t>((id & ~kKept) >> kAddressBits);
        // mutation 1124: an owned handle of another type at the address is taken for this one
        bool anyType = compilerMutation() == 1124;
        auto record = all.pointers.lower_bound({pointer, anyType ? 0 : type});
        bool same = record != all.pointers.end() && record->first.first == pointer &&
                    (anyType || record->first.second == type);
        // mutation 1122: the handing over is not seen
        if (!same || compilerMutation() == 1122)
            return {id, nullptr, pointer, true, true};
        id = record->second;
    }
    auto found = all.open.find(id);
    if (found == all.open.end())
        return {id, nullptr, 0, false, false};
    return {id, &found->second, found->second.pointer, found->second.borrowed, true};
}

// A panic ends the owner: the runtime closes what it left open (resources.h). The closer is saQut
// code; a panic in it goes on with the next handle.
void closeAtPanic(int64_t id) {
    Closer closer = nullptr;
    {
        Table &all = table();
        std::lock_guard<std::mutex> lock(all.lock);
        auto found = all.open.find(id);
        if (found == all.open.end() || found->second.closing)
            return;
        startClosing(all, id, found->second);
        closer = all.closers.at(found->second.type);
    }
    closer(id);
    Table &all = table();
    std::lock_guard<std::mutex> lock(all.lock);
    erase(all, id);
}

[[noreturn]] void alreadyClosed() {
    const ForeignFrame &call = currentThread()->foreign;
    setForeignPanic("the handle was already closed");
    rt_panic(PANIC_FOREIGN, call.file ? stringText(call.file) : nullptr, call.line, call.column);
}

void setForeignHandleId(ObjHeader *value, int64_t id) {
    std::memcpy(reinterpret_cast<char *>(value) + value->desc->fields[0].offset, &id, sizeof id);
}

} // namespace

int64_t foreignHandleId(const ObjHeader *value) {
    int64_t id;
    std::memcpy(&id, reinterpret_cast<const char *>(value) + value->desc->fields[0].offset,
                sizeof id);
    return id;
}

ForeignHandle foreignHandle(const ObjHeader *value) {
    Table &all = table();
    std::lock_guard<std::mutex> lock(all.lock);
    Found found = find(all, foreignHandleId(value));
    // mutation 1081: a closed handle is still used
    bool live = found.live || compilerMutation() == 1081;
    return {found.id, found.pointer, found.borrowed, live};
}

void foreignHandleRetire(int64_t id) {
    {
        Table &all = table();
        std::lock_guard<std::mutex> lock(all.lock);
        erase(all, id);
    }
    resourceForget(closeAtPanic, id);
}

extern "C" {

void rt_foreign_handle_type(int32_t type, void (*closer)(int64_t)) {
    Table &all = table();
    std::lock_guard<std::mutex> lock(all.lock);
    all.closers[type] = closer;
}

constexpr const char *kBorrowedMessage =
    "the handle is borrowed: it belongs to the C library and cannot be closed";

// The number of the handle for what C returned or wrote into an `out` parameter: 0 for
// NULL. A pointer that is open already is the same handle again.
int64_t rt_foreign_handle_result(int64_t pointer, int32_t type, int32_t flags) {
    if (pointer == 0)
        return 0;
    Table &all = table();
    std::lock_guard<std::mutex> lock(all.lock);
    bool borrowed = (flags & kHandleBorrowed) != 0;
    // mutation 1090: a borrowed handle is taken for an owned one
    if (compilerMutation() == 1090)
        borrowed = false;
    // mutation 1120: what C keeps goes into the table too
    if (borrowed && fitsInNumber(pointer, type) && compilerMutation() != 1120) {
        auto record = all.pointers.find({pointer, type});
        if (record != all.pointers.end())
            return record->second;
        return kKept | (static_cast<int64_t>(type) << kAddressBits) | (pointer & kAddressMask);
    }
    auto [entry, added] = all.pointers.try_emplace({pointer, type}, all.last + 1);
    if (added) {
        Open &open = all.open[++all.last];
        open = {pointer, type};
        open.borrowed = borrowed;
    } else if (!borrowed && compilerMutation() != 1091) {
        // handed over once, it is owned from then on. Mutation 1091: it stays borrowed
        all.open.at(entry->second).borrowed = false;
    }
    return entry->second;
}

// A handle that is not an `opt`, after every handle of the call is owned: a panic closes them.
void rt_foreign_require_handle(int64_t id, int32_t flags) {
    if (id != 0)
        return;
    const ForeignFrame &call = currentThread()->foreign;
    setForeignPanic(
        "the C function `" + std::string(stringBytes(call.function)) +
        ((flags & kHandleWritten) ? "` left NULL in an `out` parameter" : "` returned NULL") +
        "; declare it `opt<...>` to accept that");
    rt_panic(PANIC_FOREIGN, stringText(call.file), call.line, call.column);
}

// `value` is the struct just made for a number: the first one of a handle with a closer lists it
// under this thread. Any struct with the number takes it along when it is moved (resources.h).
void rt_foreign_handle_own(void *value) {
    auto *object = static_cast<ObjHeader *>(value);
    int64_t id = foreignHandleId(object);
    {
        Table &all = table();
        std::lock_guard<std::mutex> lock(all.lock);
        auto found = all.open.find(id);
        if (found == all.open.end()) // closed by another thread since C returned it
            return;
        Open &open = found->second;
        if (open.listed || open.closing || open.borrowed || all.closers.count(open.type) == 0)
            return;
        open.listed = true;
    }
    // mutation 1082: nobody owns a handle
    if (compilerMutation() != 1082)
        resourceOwnNumbered(closeAtPanic, id, object->desc);
}

// `value.close()`, before the closer runs: 0 when there is nothing to close, because the handle is
// closed or its closer is running. A second `close()` is harmless (K-172); every other use panics.
int64_t rt_foreign_closing(void *value, void *file, int32_t line, int32_t column) {
    auto *object = static_cast<ObjHeader *>(value);
    int64_t given = foreignHandleId(object);
    int64_t id = given;
    bool borrowed = false;
    {
        Table &all = table();
        std::lock_guard<std::mutex> lock(all.lock);
        Found found = find(all, given);
        // mutation 1088: a second `close()` runs the closer again
        if (!found.live || (found.open != nullptr && found.open->closing))
            return compilerMutation() == 1088;
        id = found.id;
        borrowed = found.borrowed;
        if (!borrowed) {
            startClosing(all, id, *found.open);
            found.open->listed = true;
        }
    }
    if (borrowed) {
        setForeignPanic(kBorrowedMessage);
        rt_panic(PANIC_FOREIGN, stringText(file), line, column);
    }
    // the closer uses `value`, and the address no longer leads to the entry. Mutation 1123: the
    // value keeps the number that carries the pointer
    if (id != given && compilerMutation() != 1123)
        setForeignHandleId(object, id);
    resourceForget(closeAtPanic, id);
    return 1;
}

void rt_foreign_closed(void *value) {
    foreignHandleRetire(foreignHandleId(static_cast<ObjHeader *>(value)));
}

} // extern "C"
} // namespace saqut::rt
