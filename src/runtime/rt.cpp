#include "runtime/rt.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/defer.h"
#include "runtime/http_client.h"
#include "runtime/lab/Hooks.h"
#include "runtime/net.h"
#include "runtime/terminal_mode.h"
#include "runtime/tsan.h"
#include "support/DecimalText.h"

#include "runtime/Experiment.h"
#include "runtime/cycles.h"
#include "runtime/handle.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/letters.h"
#include "support/CompilerMutation.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace saqut::rt {

bool gDebugChecks = false;
static bool gLockChecks = false;

namespace {

DebugStats gStats{0, 0};
std::vector<std::string> gArgs;

struct StrHdr {
    int64_t rc;
    const TypeDesc *desc;
    int64_t len;
    int64_t letters; // code point count, -1 while not known (std letterCount fills it)
    unsigned char bytes[];
};
using ArrHdr = ArrayHeader;
static_assert(offsetof(StrHdr, bytes) == 32);

// The dead-object list, the draining flag and the leak counter live in the memory of the running
// thread (memory.h), found from the stack pointer, so none of this is thread_local.

[[noreturn]] void badHeader(const void *obj, const char *when) {
    std::fflush(stdout);
    std::fprintf(stderr, "saqut runtime: desc validation failed (%s) object=%p\n", when, obj);
    std::fflush(stderr);
    endProcess(102);
}

void checkDesc(const TypeDesc *d, const void *obj, const char *when) {
    if (!d || d->version != TYPEDESC_VERSION || d->kind < KIND_OBJ || d->kind > KIND_STRING)
        badHeader(obj, when);
}

} // namespace

const char *stringText(const void *string) {
    return reinterpret_cast<const char *>(static_cast<const StrHdr *>(string)->bytes);
}

namespace {
thread_local std::string tForeignPanic;
thread_local std::string tRangePanic = "the low limit is greater than the high limit";
} // namespace

void setRangePanic(std::string_view low, std::string_view high) {
    tRangePanic = "low (" + std::string(low) + ") is greater than high (" + std::string(high) + ")";
}

void setForeignPanic(std::string text) { tForeignPanic = std::move(text); }

const char *panicMessage(int32_t code) {
    switch (code) {
    case PANIC_RANGE_ORDER:
        return tRangePanic.c_str();
    case PANIC_FOREIGN:
        return tForeignPanic.c_str();
    case PANIC_BOUNDS:
        return "array index out of bounds";
    case PANIC_OVERFLOW:
        return "integer overflow";
    case PANIC_LATIN1:
        return "character does not fit in Latin-1";
    case PANIC_JSON_KIND:
        return "the JSON value is not of the kind this operation needs";
    case PANIC_TOML_KIND:
        return "the TOML value is not of the kind this operation needs";
    case PANIC_CLI_NAME:
        return "the name is not defined on this Cli";
    case PANIC_DECIMAL_OVERFLOW:
        return "decimal overflow";
    case PANIC_DIV_ZERO:
        return "division by zero or INT_MIN / -1";
    case PANIC_UNWRAP:
        return "unwrapped an empty opt (opt_unwrap)";
    case PANIC_CONV:
        return "conversion: value does not fit the target type";
    case PANIC_SHIFT:
        return "shift amount is not less than the bit width";
    case PANIC_CAPACITY:
        return "invalid array capacity";
    case PANIC_OOM:
        return "out of memory";
    case PANIC_LENGTH_CHANGED:
        return "array length changed during for-each";
    case PANIC_WALK_CHANGED:
        return "map or set changed during for-each";
    case PANIC_NUMBER_FORMAT:
        return "the text is not a valid number";
    case PANIC_NUMBER_RANGE:
        return "the number does not fit the target type";
    case PANIC_SHARED:
        return "value is still referenced elsewhere; use copy";
    case PANIC_CHANNEL_CAPACITY:
        return "negative channel capacity";
    case PANIC_STACK_OVERFLOW:
        return "stack overflow";
    case PANIC_POISONED:
        return "mutex is poisoned";
    default:
        return "unknown panic";
    }
}

void setProgramArgs(std::vector<std::string> args) { gArgs = std::move(args); }
const std::vector<std::string> &programArgs() { return gArgs; }
int64_t liveAllocations() {
#ifdef SAQUT_EXPERIMENT
    if (experiment::noRc())
        return 0; // NORC never frees: the leak check is off in this mode
#endif
    return liveAllocationsOfAllIsolates() + liveHandles();
}
bool debugChecksEnabled() { return gDebugChecks; }
bool lockChecksEnabled() { return gLockChecks; }
void setLockChecks(bool on) { gLockChecks = on; }
static bool gStrictLeaks = false;
bool strictLeaks() { return gStrictLeaks; }
void setStrictLeaks(bool on) { gStrictLeaks = on; }
void setDebugChecks(bool on) { gDebugChecks = on; }
void finishProgram(bool debugReport) {
    if (gDebugChecks) {
        httpClientDropIdle(); // kept connections are not left open by the program
        netReportUnclosed();
    }
    drainHandles(); // before the last collection: what it releases may be cyclic
    finishCycles(currentMemory(), debugReport);
    Isolate *isolate = currentIsolate();
    for (void *string : isolate->immortalStrings) { // after the last thing that could read them
        noteCollectedObject(string);
        rt_free(string);
    }
    isolate->immortalStrings.clear();
}
void noteCreatedObject() {
    if (gDebugChecks)
        __atomic_fetch_add(&gStats.created, 1, __ATOMIC_RELAXED);
}
void noteCollectedObject(const void *object) {
    if (!gDebugChecks)
        return;
    checkDesc(static_cast<const ObjHeader *>(object)->desc, object, "death");
    __atomic_fetch_add(&gStats.validated, 1, __ATOMIC_RELAXED);
}
DebugStats debugStats() { return gStats; }

extern "C" {

// The single descriptor of the string type (here so the runtime can also create strings)
const TypeDesc rt_desc_string = {TYPEDESC_VERSION, KIND_STRING, "string", (int64_t)sizeof(StrHdr),
                                 nullptr,          nullptr,     CODE_U8,  0,
                                 nullptr,          1,           0,        0,
                                 nullptr};

[[noreturn]] void rt_panic(int32_t code, const char *file, int32_t line, int32_t col) {
    if (threadHandlePanic(code, file, line, col))
        __builtin_unreachable(); // a spawned thread dies, the others go on
    std::fflush(stdout);
    std::fprintf(stderr, "panic: %s at %s:%d:%d\n", panicMessage(code), file ? file : "<unknown>",
                 line, col);
    std::fflush(stderr);
    runPanicDeferred(code);
    std::fflush(stdout);
    endProcess(101);
}

int64_t rt_bits_of_f64(double value) {
    int64_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}
double rt_f64_of_bits(int64_t bits) {
    double value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

// A panic raised by frontend code (HIR has no panic instruction): the file name comes as a saQut
// string (its bytes are NUL-terminated), the code is a PanicCode.
[[noreturn]] void rt_panic_at(void *file, int32_t code, int32_t line, int32_t col) {
    auto *name = static_cast<StrHdr *>(file);
    rt_panic(code, name ? reinterpret_cast<const char *>(name->bytes) : nullptr, line, col);
}

#ifdef SAQUT_EXPERIMENT
// Experiment-mode allocation (kept out of line and cold so the normal rt_alloc/rt_free stay as
// small as in the production build): returns null when the normal malloc path should serve the
// request.
[[gnu::noinline, gnu::cold]] static void *experimentAlloc(int64_t size) {
    auto &x = experiment::state();
    if (x.fastAlloc) {
        if (void *q = experiment::fastAllocate((size_t)size)) {
            ++currentMemory()->live;
            return q;
        }
    }
    if (x.countRc || x.noRc) {
        size_t rounded = ((size_t)size + 15) & ~(size_t)15;
        x.bytesAllocated += (int64_t)rounded;
        if (x.noRc) { // bump from the pre-populated region; rt_free is a no-op
            if (x.used + rounded > x.regionBytes) {
                std::fflush(stdout);
                std::fputs("fatal: norc region exhausted\n", stderr);
                endProcess(103);
            }
            void *q = x.region + x.used;
            x.used += rounded;
            ++currentMemory()->live;
            return q;
        }
    }
    return nullptr;
}

[[gnu::noinline, gnu::cold]] static void experimentCountNew() { ++experiment::state().allocations; }

// true when the experiment mode consumed the free
[[gnu::noinline, gnu::cold]] static bool experimentFree(void *p) {
    if (experiment::noRc())
        return true;
    if (experiment::state().fastAlloc && experiment::fastOwns(p)) {
        --currentMemory()->live;
        experiment::fastRelease(p);
        return true;
    }
    return false;
}
#endif

static inline void *allocatePlain(Memory *memory, int64_t size, BlockKind kind) {
    void *p = heapAlloc(memory->heap, (size_t)size, kind);
    ++memory->live;
    return p;
}

// The block may belong to another thread's heap (a moved value).
static inline void freePlain(Memory *memory, void *p) {
    --memory->live;
    heapRelease(memory->heap, p);
}

void *rt_alloc(int64_t size) {
    if (size <= 0)
        size = 1;
#ifdef SAQUT_EXPERIMENT
    if (__builtin_expect(experiment::state().special, 0))
        if (void *q = experimentAlloc(size))
            return q;
#endif
    return allocatePlain(currentMemory(), size, BlockKind::Raw);
}

void rt_free(void *p) {
    if (!p)
        return;
#ifdef SAQUT_EXPERIMENT
    if (__builtin_expect(experiment::state().special, 0) && experimentFree(p))
        return;
#endif
    freePlain(currentMemory(), p);
}

// New heap object: rc = 1 (owned), desc written. Every heap object is born here.
void *rt_new(const TypeDesc *desc, int64_t size) {
    if (__builtin_expect(gDebugChecks, 0)) { // before anything that needs a runtime stack
        checkDesc(desc, nullptr, "creation");
        checkIsolateThread(currentIsolate());
        __atomic_fetch_add(&gStats.created, 1, __ATOMIC_RELAXED);
    }
    Memory *memory = currentMemory();
    if (__builtin_expect(memory->collectionPending, 0) && !memory->draining)
        runPendingCollection();
    // one experiment check per object: the experiment path counts and allocates, the plain path
    // never looks again
    ObjHeader *h;
#ifdef SAQUT_EXPERIMENT
    if (__builtin_expect(experiment::state().special, 0)) {
        experimentCountNew();
        h = static_cast<ObjHeader *>(rt_alloc(size));
    } else
#endif
        h = static_cast<ObjHeader *>(
            allocatePlain(memory, size <= 0 ? 1 : size, BlockKind::Object));
    h->rc = 1;
    h->desc = desc;
    return h;
}

// An object whose count dropped to 0. The first call drains the list; nested calls made
// during draining (the field releases of drop functions) only append to the list.
// Frees what an object owns besides its fields (an array's data block) once drop() released the
// fields.
static inline void dropOwnedBlocks(ObjHeader *o) {
    const TypeDesc *d = o->desc;
    if (d->drop)
        d->drop(o);              // releases fields only
    if (d->kind == KIND_ARRAY) { // the data block
        auto *array = static_cast<ArrHdr *>(static_cast<void *>(o));
        rt_free(array->data);
        array->data = nullptr;
    }
}

// The dead objects of a thread whose drain was cut off by a stack overflow (runtime/unwind.cpp).
void rt_finish_drain(void *owner) {
    Memory &memory = *static_cast<Memory *>(owner);
    while (memory.deadHead) {
        auto *o = static_cast<ObjHeader *>(memory.deadHead);
        memory.deadHead = reinterpret_cast<void *>(o->rc & ~RC_MOVED);
        dropOwnedBlocks(o);
        freePlain(&memory, o);
    }
    memory.draining = false;
}

// An object whose count dropped to 0. The first call drains the list; nested calls made
// during draining (the field releases of drop functions) only append to the list.
// Objects that carry a flag (weak target, candidate buffer entry) are rare: they take a cold
// branch.
// The hottest function of allocation-bound programs: aligned, so that its speed does not depend on
// what the linker puts before it.
__attribute__((aligned(64))) void rt_release_dead(void *obj) {
    stackHeadroom();
    auto *h = static_cast<ObjHeader *>(obj);
    const int64_t word = h->rc;
    if (gDebugChecks) { // validate while the object is still alive (count 0, desc intact)
        if ((word & RC_COUNT_MASK) != 0)
            badHeader(obj, "death: rc != 0");
        checkDesc(h->desc, obj, "death");
        __atomic_fetch_add(&gStats.validated, 1, __ATOMIC_RELAXED);
    }
    if (__builtin_expect((word & RC_HAS_WEAK) != 0, 0))
        weakTargetDied(obj); // weak boxes see null from now on
    Memory *memory = currentMemory();
    if (__builtin_expect((word & RC_BUFFERED) != 0,
                         0)) // the candidate bit dies with the block (K-113)
        candidateDied(*memory, obj, (word & RC_MOVED) != 0);
    // The rc field now means "next dead object". The moved bit stays: the heap walk of the thread
    // whose page this is must go on skipping an object another thread is releasing.
    h->rc = reinterpret_cast<int64_t>(memory->deadHead) | (word & RC_MOVED);
    memory->deadHead = obj;
    if (memory->draining)
        return;
    memory->draining = true;
#ifdef SAQUT_EXPERIMENT
    const bool special = experiment::state().special; // read once per drain, not once per object
#else
    constexpr bool special = false;
#endif
    while (memory->deadHead) {
        auto *o = static_cast<ObjHeader *>(memory->deadHead);
        memory->deadHead = reinterpret_cast<void *>(o->rc & ~RC_MOVED);
        dropOwnedBlocks(o);
        if (special)
            rt_free(o);
        else
            freePlain(memory, o);
    }
    memory->draining = false;
}

// A computed `const` string global (K-126/3): from now on its count never changes, so every thread
// may read it. The program's end frees it.
void rt_string_immortalize(void *string) {
    auto *header = static_cast<ObjHeader *>(string);
    if (header->rc < 0)
        return; // a literal
    indexLetters(header);
    header->rc = RT_IMMORTAL;
    Isolate *isolate = currentIsolate();
    std::lock_guard<std::mutex> lock(isolate->memoryLock);
    isolate->immortalStrings.push_back(string);
}

// Every runtime string carries a zero tail of kStringTailBytes after its bytes (the NUL, three
// more, and the flag of the letter table that follows, letters.h): the for-each reads one byte past
// the text and the copy of a short piece reads 8 bytes of a source that has fewer left.
static StrHdr *allocString(int64_t n) {
    // mutation 120: the old one-byte tail (only the NUL), so the reads above leave the block
    int64_t tail = compilerMutation() == 120 ? 1 : kStringTailBytes;
    if (n < 0 || n > INT64_MAX / 2)
        rt_panic(PANIC_OVERFLOW, nullptr, 0, 0);
    auto *s = static_cast<StrHdr *>(
        rt_new(&rt_desc_string, (int64_t)sizeof(StrHdr) + n + tail + letterTableBytes(n)));
    s->len = n;
    s->letters = -1;
    std::memset(s->bytes + n, 0, (size_t)tail);
    return s;
}

// A piece of at most this many bytes is copied with two fixed size moves instead of two calls.
static constexpr int64_t kShortSliceBytes = 8;
static_assert(kShortSliceBytes <= kStringTailBytes);

// Reads 8 bytes from a source that has only `count` more: the rest is its zero tail (from <= len).
// The new block has count + kStringTailBytes of room, so both moves stay inside it.
static StrHdr *shortString(const unsigned char *source, int64_t count) {
    auto *s = static_cast<StrHdr *>(
        rt_new(&rt_desc_string, (int64_t)sizeof(StrHdr) + count + kStringTailBytes));
    s->len = count;
    s->letters = -1;
    std::memcpy(s->bytes, source, (size_t)kShortSliceBytes);
    // mutation 705: the bytes after the piece are left as the source has them
    if (compilerMutation() != 705)
        std::memset(s->bytes + count, 0, (size_t)kStringTailBytes);
    return s;
}

// The bytes [from, from + count) of `text` as a string; the caller guarantees the range (a short
// copy may read the zero tail). One ASCII byte allocates nothing.
void *rt_string_slice(void *text, int64_t from, int64_t count) {
    stackHeadroom();
    const unsigned char *bytes =
        reinterpret_cast<const unsigned char *>(static_cast<StrHdr *>(text)->bytes) + from;
    // mutation 702: a lone byte above 127 is taken for an ASCII letter
    if (count == 1 && (bytes[0] < 128 || compilerMutation() == 702))
        return readyLetter(bytes[0]);
    if (count > 0 && count <= kShortSliceBytes)
        return shortString(bytes, count);
    StrHdr *s = allocString(count);
    std::memcpy(s->bytes, bytes, (size_t)count);
    return s;
}

void *rt_string_concat(void *a, void *b) {
    auto *x = static_cast<StrHdr *>(a), *y = static_cast<StrHdr *>(b);
    int64_t n = x->len + y->len;
    if (n < x->len)
        rt_panic(PANIC_OVERFLOW, nullptr, 0, 0);
    StrHdr *s = allocString(n);
    std::memcpy(s->bytes, x->bytes, (size_t)x->len);
    std::memcpy(s->bytes + x->len, y->bytes, (size_t)y->len);
    // the letters are the non-continuation bytes, so counts add up exactly
    if (x->letters >= 0 && y->letters >= 0)
        s->letters = x->letters + y->letters;
    return s;
}

int64_t rt_string_eq(void *a, void *b) {
    auto *x = static_cast<StrHdr *>(a), *y = static_cast<StrHdr *>(b);
    return x == y || (x->len == y->len && std::memcmp(x->bytes, y->bytes, (size_t)x->len) == 0);
}

void *rt_array_new(const TypeDesc *desc, int64_t cap) {
    if (cap < 0)
        rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    int64_t es = desc->elemSize;
    if (cap && es > INT64_MAX / cap)
        rt_panic(PANIC_OOM, nullptr, 0, 0);
    auto *a = static_cast<ArrHdr *>(rt_new(desc, (int64_t)sizeof(ArrHdr)));
    a->len = 0;
    a->cap = 0; // consistent while the data block is allocated: a stack overflow can end the thread
    a->data = nullptr;
    a->data = cap ? rt_alloc(cap * es) : nullptr;
    a->cap = cap;
    return a;
}

// n elements, len = cap = n, all bytes zero. Zero must already be a valid element value for the
// caller (the verifier checks this). Allocated from the heap and zeroed with one memset.
void *rt_array_new_zero(const TypeDesc *desc, int64_t n) {
    if (n < 0)
        rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    int64_t es = desc->elemSize;
    if (n && es > INT64_MAX / n)
        rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    auto *a = static_cast<ArrHdr *>(rt_new(desc, (int64_t)sizeof(ArrHdr)));
    a->len = 0; // empty until the data is zeroed: a stack overflow can end the thread in between
    a->cap = 0;
    a->data = nullptr;
    if (n) {
#ifdef SAQUT_EXPERIMENT
        if (__builtin_expect(experiment::state().special, 0) &&
            (experiment::countRc() || experiment::noRc())) {
            a->data = rt_alloc(n * es); // counted; the NORC region is fresh (zero) memory
            if (!experiment::noRc())
                std::memset(a->data, 0, (size_t)(n * es));
            a->len = a->cap = n;
            return a;
        }
#endif
        a->data = allocatePlain(currentMemory(), n * es, BlockKind::Raw);
        std::memset(a->data, 0, (size_t)(n * es));
        a->len = a->cap = n;
    }
    return a;
}

// n elements, len = cap = n, the element bytes are NOT initialized. Only array_new_uninit makes
// these, and the HeavyIR verifier makes the very next use of the result a full bytes_copy.
void *rt_array_new_uninit(const TypeDesc *desc, int64_t n) {
    if (n < 0)
        rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    int64_t es = desc->elemSize;
    if (n && es > INT64_MAX / n)
        rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    auto *a = static_cast<ArrHdr *>(rt_new(desc, (int64_t)sizeof(ArrHdr)));
    a->len = n;
    a->cap = n;
    a->data = n ? rt_alloc(n * es) : nullptr;
    return a;
}

// call_table on an anyobj<T>: the functions of table `shape` in the object's descriptor. The
// verifier guarantees the table is there (anyobj_from checks it); a miss is an internal error.
void *const *rt_table_functions(const void *obj, const void *shape) {
    const TypeDesc *d = static_cast<const ObjHeader *>(obj)->desc;
    for (uint32_t i = 0; i < d->tableCount; ++i)
        if (d->tables[i].shape == shape)
            return d->tables[i].functions;
    std::fprintf(stderr, "internal error: %s carries no function table %p\n", d->name, shape);
    std::abort();
}

// Called only when len == cap (the fast path is inline). The data block moves, the header stays.
// A data block for the array `owner`: from the heap of the running thread (ADR-9/1), also when the
// array itself was moved here from another thread.
static void *allocFor(const void *owner, int64_t bytes) {
#ifdef SAQUT_EXPERIMENT
    if (__builtin_expect(experiment::state().special, 0))
        return rt_alloc(bytes); // the owner may live in an experiment region
#endif
    Memory *memory = currentMemory();
    Heap *heap =
        compilerMutation() == 177 ? heapOf(owner) : memory->heap; // mutation 177: the owner's heap
    void *block = heapAlloc(heap, (size_t)bytes, BlockKind::Raw);
    ++memory->live;
    return block;
}

void rt_array_grow(void *arr) {
    auto *a = static_cast<ArrHdr *>(arr);
    int64_t es = a->desc->elemSize;
    int64_t ncap = a->cap ? a->cap * 2 : 4;
    if (ncap < a->cap || es > INT64_MAX / ncap)
        rt_panic(PANIC_OOM, nullptr, 0, 0);
    void *nd = allocFor(a, ncap * es);
    if (a->len)
        std::memcpy(nd, a->data, (size_t)(a->len * es));
    rt_free(a->data);
    a->data = nd;
    a->cap = ncap;
}

// Room for at least `n` elements (std `reserve`: the members that know their result size).
void rt_array_reserve(void *arr, int64_t n) {
    auto *a = static_cast<ArrHdr *>(arr);
    if (n <= a->cap)
        return;
    int64_t es = a->desc->elemSize;
    if (es > INT64_MAX / n)
        rt_panic(PANIC_OOM, nullptr, 0, 0);
    void *nd = allocFor(a, n * es);
    if (a->len)
        std::memcpy(nd, a->data, (size_t)(a->len * es));
    rt_free(a->data);
    a->data = nd;
    a->cap = n;
}

#ifdef SAQUT_EXPERIMENT
// Called by generated code on every retain / release that really writes a counter (--rc-count).
void rt_exp_retain() { ++experiment::state().retains; }
void rt_exp_release() { ++experiment::state().releases; }
#endif

// ---- AOT entry: the C `main` emitted by the compiler wraps saqut_main with these
// SAQUT_RT_CHECKS=1 turns on desc checking (same as --debug in the JIT).
static Isolate *gAotIsolate = nullptr;
void rt_aot_init(int32_t argc, char **argv) {
    gArgs.clear();
    for (int i = 1; i < argc; ++i)
        gArgs.emplace_back(argv[i]);
    const char *e = std::getenv("SAQUT_RT_CHECKS");
    gDebugChecks = e && e[0] == '1';
    gAotIsolate = isolateCreate();
}

// `saqut_entry` is emitted by the compiler (it calls the program's main and returns its value, 0
// for a void main).
extern "C" int64_t saqut_entry() __attribute__((weak));
struct AotRun {
    int64_t result = 0;
};
static void aotThunk(void *raw) {
    static_cast<AotRun *>(raw)->result = saqut_entry();
    finishProgram(gDebugChecks); // the program-end collection runs on the isolate's stack too
}
// Runs the program on the isolate's own aligned stack (B1).
int64_t rt_aot_run() {
    AotRun run;
    runOnNewStack(gAotIsolate, 0, aotThunk, &run);
    return run.result;
}
int32_t rt_aot_finish(int64_t ret) {
    std::fflush(stdout);
    lab::programEnding();
    int64_t live = liveAllocations();
    // As under `run`: the runtime's own threads still walk the isolates while the process exits,
    // and would walk into a list that the exit has destroyed.
    isolateDestroy(gAotIsolate);
    if (live != 0 && !anyThreadPanicked()) {
        std::fprintf(stderr, "LEAK: %lld live allocations when @main finished\n", (long long)live);
        return 3;
    }
    if (gDebugChecks) {
        if (gStats.created != gStats.validated && !anyThreadPanicked()) {
            std::fprintf(stderr, "saqut-desc: created=%lld validated=%lld\n",
                         (long long)gStats.created, (long long)gStats.validated);
            return 4;
        }
    }
    return (int32_t)ret;
}

// The text and its newline under one lock of the stream: lines of two threads do not mix. A thread
// must not die of a stack overflow while it holds that lock (every later print would wait forever),
// so the room is checked before taking it; no `printf` to stdout for the same reason.
static void printLine(const void *text, int64_t length) {
    stackHeadroom();
    flockfile(stdout);
    saqut::rt::tsanLocked(stdout);
    fwrite_unlocked(text, 1, (size_t)length, stdout);
    fputc_unlocked('\n', stdout);
    saqut::rt::tsanUnlocking(stdout);
    funlockfile(stdout);
}

// ---- output functions of .hir programs (declared with extern)
void print_i64(int64_t v) {
    if (saqut::compilerMutation() == 234) { // mutation 234: `printf`, no room checked
        std::printf("%lld\n", (long long)v);
        return;
    }
    char text[32];
    printLine(text, std::snprintf(text, sizeof text, "%lld", (long long)v));
}
void print_u64(uint64_t v) {
    char text[32];
    printLine(text, std::snprintf(text, sizeof text, "%llu", (unsigned long long)v));
}
// Every NaN is written `nan`: its sign bit says nothing about the value.
static bool writtenAsNan(double v) {
    return std::isnan(v) && saqut::compilerMutation() != 764; // mutation 764: `-nan` shows
}
void print_f64(double v) {
    char text[64];
    printLine(text, std::snprintf(text, sizeof text, "%.17g", writtenAsNan(v) ? NAN : v));
}
void print_bool(uint64_t v) { // i1: only bit 0 is valid
    (v & 1) ? printLine("true", 4) : printLine("false", 5);
}
// ---- frontend (.sqt) builtins. All return an owned (+1) string when they produce one.
static void *newString(const char *p, int64_t n) {
    StrHdr *s = allocString(n);
    if (n)
        std::memcpy(s->bytes, p, (size_t)n);
    return s;
}
void rt_print(void *s) {
    stackHeadroom(); // a thread must not die of a stack overflow holding the stream's lock
    auto *h = static_cast<StrHdr *>(s);
    std::fwrite(h->bytes, 1, (size_t)h->len, stdout);
}
void rt_println(void *s) {
    auto *h = static_cast<StrHdr *>(s);
    printLine(h->bytes, h->len);
}
void *rt_i64_to_string(int64_t v) {
    char b[32];
    int n = std::snprintf(b, sizeof b, "%lld", (long long)v);
    return newString(b, n);
}
// double -> string: std::to_chars without a precision gives the shortest text that reads back as
// the very same double (DECISIONS.md L-3.13); it is locale independent.
void *rt_f64_to_string(double v) {
    char b[64];
    auto result = std::to_chars(b, b + sizeof b, writtenAsNan(v) ? static_cast<double>(NAN) : v);
    return newString(b, result.ptr - b);
}
// `dec` -> string: the shortest exact text (support/DecimalText.h)
// written straight into the new string: no temporary text
void *rt_dec_to_string(__int128 raw) {
    decimal::Text text(raw);
    // mutation 322: a zero stays behind a fraction
    bool padded = compilerMutation() == 322 && text.fractionDigits != 0;
    StrHdr *string = allocString((int64_t)text.length() + padded);
    text.write(reinterpret_cast<char *>(string->bytes));
    if (padded)
        string->bytes[text.length()] = '0';
    return string;
}
// string -> `dec`: `-? digits [. digits]`, at most 18 fraction digits, inside the range; anything
// else returns false and leaves 0 in `out`.
bool rt_string_to_dec(void *text, __int128 *out) {
    auto *string = static_cast<StrHdr *>(text);
    std::string_view view(reinterpret_cast<const char *>(string->bytes), (size_t)string->len);
    if (compilerMutation() == 323) // mutation 323: what follows the number is ignored
        view = view.substr(0, view.find_first_not_of("-.0123456789"));
    __int128 raw = 0;
    bool ok = decimal::parse(view, raw, false) == decimal::Parse::Ok;
    std::memcpy(out, &raw, sizeof raw);
    return ok;
}
// `dec` -> double, correctly rounded
double rt_dec_to_f64(__int128 raw) {
    std::string text = decimal::format(raw);
    double value = 0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}
// double -> `dec`: the value of the double's shortest text (support/DecimalText.h). NaN, infinity
// and values that do not fit give the smallest raw value, which no double produces (it has 39
// digits); the generated code panics on it.
__int128 rt_f64_to_dec(double value) {
    __int128 raw = 0;
    // mutation 318: the binary value next to the written one is taken
    if (!decimal::fromDouble(value, raw, compilerMutation() == 318))
        return static_cast<__int128>(static_cast<unsigned __int128>(1) << 127);
    return raw;
}
namespace {

decimal::Parse parseText(void *text, __int128 &raw) {
    auto *string = static_cast<StrHdr *>(text);
    std::string_view view(reinterpret_cast<const char *>(string->bytes), (size_t)string->len);
    return decimal::parse(view, raw, false);
}

} // namespace

// `s as decimal` (K-79, K-138): the whole text must be `-? digits [. digits]` with at most 18
// digits after the point; anything else panics, and so does a value outside the range.
__int128 rt_string_to_dec_checked(void *text, void *file, int32_t line, int32_t column) {
    __int128 raw = 0;
    decimal::Parse result = parseText(text, raw);
    if (compilerMutation() == 329) // mutation 329: a bad text is 0, without a panic
        return raw;
    if (result == decimal::Parse::Range)
        rt_panic_at(file, PANIC_NUMBER_RANGE, line, column);
    if (result != decimal::Parse::Ok)
        rt_panic_at(file, PANIC_NUMBER_FORMAT, line, column);
    return raw;
}
// What `decimal.parse` asks first (std/string.sqt): 0 a number that fits, 10 no valid number,
// 11 does not fit, 12 more than 18 digits after the point.
int64_t rt_dec_text_problem(void *text) {
    __int128 raw = 0;
    switch (parseText(text, raw)) {
    case decimal::Parse::Ok:
        return 0;
    case decimal::Parse::Range:
        return 11;
    case decimal::Parse::Precision:
        return compilerMutation() == 330 ? 0 : 12; // mutation 330: too precise is "fine"
    default:
        return 10;
    }
}
namespace {

// Text as a double (DECISIONS.md K-79): the whole text must be `-? digits [. digits] [e [+-]
// digits]` (digits before or after the point). Hexadecimal floats, `inf`, `nan`, `+` and spaces
// are not part of the syntax. 0, or PANIC_NUMBER_FORMAT, or PANIC_NUMBER_RANGE for a value that is
// too large for a double.
int32_t readDouble(void *text, double &value) {
    const char *p = reinterpret_cast<const char *>(static_cast<StrHdr *>(text)->bytes);
    int64_t n = static_cast<StrHdr *>(text)->len;
    int64_t i = 0;
    auto digits = [&]() {
        int64_t begin = i;
        while (i < n && p[i] >= '0' && p[i] <= '9')
            ++i;
        return i - begin;
    };
    if (i < n && p[i] == '-')
        ++i;
    int64_t whole = digits(), fraction = 0;
    if (i < n && p[i] == '.') {
        int64_t save = i++;
        fraction = digits();
        if (fraction == 0 && whole == 0)
            i = save;
    }
    if (whole == 0 && fraction == 0)
        return PANIC_NUMBER_FORMAT;
    if (i < n && (p[i] == 'e' || p[i] == 'E')) {
        ++i;
        if (i < n && (p[i] == '+' || p[i] == '-'))
            ++i;
        if (digits() == 0)
            return PANIC_NUMBER_FORMAT;
    }
    if (i != n)
        return PANIC_NUMBER_FORMAT;
    std::string whole_text(p, (size_t)n);
    value = std::strtod(whole_text.c_str(), nullptr);
    return std::isinf(value) ? PANIC_NUMBER_RANGE : 0;
}

} // namespace

// `s as double`: a problem is a panic at (file, line, column), the place of the `as`.
double rt_string_to_f64(void *text, void *file, int32_t line, int32_t column) {
    double value = 0;
    if (int32_t problem = readDouble(text, value))
        rt_panic_at(file, problem, line, column);
    return value;
}
// What `double.parse` asks first (std/string.sqt): 0 a number that fits, 10 no valid number,
// 11 does not fit.
int64_t rt_double_text_problem(void *text) {
    double value = 0;
    int32_t problem = readDouble(text, value);
    // mutation 452: a value that is too large is "fine"
    if (problem == PANIC_NUMBER_RANGE)
        return compilerMutation() == 452 ? 0 : 11;
    return problem == 0 ? 0 : 10;
}
void *rt_bool_to_string(uint64_t v) {
    return (v & 1) ? newString("true", 4) : newString("false", 5);
}
int64_t rt_argc() { return (int64_t)gArgs.size(); }
void *rt_arg(int64_t i) {
    if (i < 0 || i >= (int64_t)gArgs.size())
        rt_panic(PANIC_BOUNDS, nullptr, 0, 0);
    return newString(gArgs[(size_t)i].data(), (int64_t)gArgs[(size_t)i].size());
}

void print_str(void *s) { rt_println(s); }

} // extern "C"

std::string_view stringBytes(const void *string) {
    auto *s = static_cast<const StrHdr *>(string);
    return {reinterpret_cast<const char *>(s->bytes), static_cast<size_t>(s->len)};
}

void *makeString(std::string_view bytes) {
    return newString(bytes.data(), static_cast<int64_t>(bytes.size()));
}

// Tests only: an extra runtime symbol (the sqt test driver registers its probe primitive).
void registerSymbol(const char *name, void *address) {
    const_cast<std::vector<std::pair<const char *, void *>> &>(symbols()).push_back(
        {name, address});
}

const std::vector<std::pair<const char *, void *>> &symbols() {
// Every function and descriptor of RuntimeFunctions.def that the JIT resolves.
#define SAQUT_SYMBOL(name) {#name, reinterpret_cast<void *>(&name)},
    static std::vector<std::pair<const char *, void *>> s = {
#define SAQUT_CALL_RUNTIME(result, name, ...) SAQUT_SYMBOL(name)
#define SAQUT_RUNTIME_FUNCTION(attributes, result, name, ...) SAQUT_SYMBOL(name)
#ifdef SAQUT_EXPERIMENT
#define SAQUT_EXPERIMENT_FUNCTION(result, name, ...) SAQUT_SYMBOL(name)
#endif
// the cast picks one of the C++ overloads of the library function
#define SAQUT_LIBRARY_FUNCTION(cast, result, name, ...)                                            \
    {#name, reinterpret_cast<void *>(cast::name)},
#define SAQUT_RUNTIME_DATA(name) {#name, (void *)&name},
#include "runtime/RuntimeFunctions.def"
    };
#undef SAQUT_SYMBOL
    return s;
}

} // namespace saqut::rt
