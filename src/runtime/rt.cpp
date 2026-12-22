#include "runtime/rt.h"
#include "runtime/tsan.h"

#include "compiler/CompilerMutation.h"
#include "runtime/Experiment.h"
#include "runtime/cycles.h"
#include "runtime/handle.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"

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
    _exit(102);
}

void checkDesc(const TypeDesc *d, const void *obj, const char *when) {
    if (!d || d->version != TYPEDESC_VERSION || d->kind < KIND_OBJ || d->kind > KIND_STRING)
        badHeader(obj, when);
}

} // namespace

const char *stringText(const void *string) {
    return reinterpret_cast<const char *>(static_cast<const StrHdr *>(string)->bytes);
}

const char *panicMessage(int32_t code) {
    switch (code) {
    case PANIC_BOUNDS:
        return "array index out of bounds";
    case PANIC_OVERFLOW:
        return "integer overflow";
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
extern "C" void rt_free(void *p);
void finishProgram(bool debugReport) {
    drainHandles(); // before the last collection: what it releases may be cyclic
    finishCycles(currentMemory(), debugReport);
    Isolate *isolate = currentIsolate();
    for (void *string : isolate->immortalStrings) // after the last thing that could read them
        rt_free(string);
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

void rt_cc_candidate(void *object);
int64_t rt_channel_new(int64_t, int64_t);
bool rt_channel_send(void *, int64_t);
bool rt_channel_receive(void *);
int64_t rt_channel_received();
void rt_channel_close(void *);
int64_t rt_channel_length(void *);
int64_t rt_channel_capacity(void *);
int64_t rt_mutex_new(int64_t);
bool rt_mutex_lock(void *, int64_t);
int64_t rt_mutex_get(void *);
void rt_mutex_unlock(void *, int64_t);
int64_t rt_mutex_enter(int64_t, int64_t);
int64_t rt_mutex_leave(int64_t);
int64_t rt_atomic_new(int64_t);
int64_t rt_held_enter();
void rt_held_set(int64_t, int64_t, int64_t);
void rt_held_leave(int64_t);
int64_t rt_bits_of_f64(double);
double rt_f64_of_bits(int64_t);
void rt_isolate_globals(int64_t bytes);
int64_t rt_spawn(void (*entry)());
int64_t rt_spawn_with(void (*)(int64_t), int64_t, const void *);
int64_t rt_callback_with(void (*)(int64_t), int64_t);
void rt_wait_threads();
void rt_transfer_check(int64_t, void *, int32_t, int32_t);
void rt_share_freeze(int64_t, void *, int32_t, int32_t);
int64_t rt_deep_copy(int64_t);
int64_t rt_deep_copy_crossing(int64_t);
int64_t rt_cpu_count();
void rt_set_max_running(int64_t);
int64_t rt_max_running();
void rt_set_preemption(int64_t);
void rt_yield();
void rt_yield_preempted();
void rt_park();
void rt_unpark(int64_t id);
void rt_join(int64_t id);
void rt_sleep(int64_t milliseconds);
int64_t rt_thread_self();
bool rt_thread_alive(int64_t id);
int64_t rt_thread_count();
void rt_test_block(int64_t milliseconds);
int64_t rt_cc_collect();
void rt_cc_set_mode(int64_t mode);
int64_t rt_cc_stat(int64_t which);
void *rt_weak_new(void *object);
void *rt_weak_get(void *box);
extern const TypeDesc rt_desc_weakbox;

// The single descriptor of the string type (here so the runtime can also create strings)
extern const TypeDesc rt_desc_string;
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
    _exit(101);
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

// A retain wrapped the 32-bit count (generated code, cold branch).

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
                _exit(103);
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
    countLetters(header);
    header->rc = RT_IMMORTAL;
    Isolate *isolate = currentIsolate();
    std::lock_guard<std::mutex> lock(isolate->memoryLock);
    isolate->immortalStrings.push_back(string);
}

// Every runtime string carries a zero tail of kStringTailBytes after its bytes (the NUL plus
// three more): an unchecked UTF-8 decoder that meets a truncated sequence at the end still reads
// inside the block (DECISIONS.md L-3.11, docs/heavyir-lowering.md "String padding").
static StrHdr *allocString(int64_t n) {
    // mutation 120: the old one-byte tail (only the NUL), so an unchecked decoder reads past the
    // block
    int64_t tail = compiler::compilerMutation() == 120 ? 1 : kStringTailBytes;
    if (n < 0 || n > INT64_MAX - (int64_t)sizeof(StrHdr) - tail)
        rt_panic(PANIC_OVERFLOW, nullptr, 0, 0);
    auto *s = static_cast<StrHdr *>(rt_new(&rt_desc_string, (int64_t)sizeof(StrHdr) + n + tail));
    s->len = n;
    s->letters = -1;
    std::memset(s->bytes + n, 0, (size_t)tail);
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
    Heap *heap = compiler::compilerMutation() == 177
                     ? heapOf(owner)
                     : memory->heap; // mutation 177: the owner's heap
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
    int64_t live = liveAllocations();
    if (live != 0 && !anyThreadPanicked()) {
        std::fprintf(stderr, "LEAK: %lld live allocations when @main finished\n", (long long)live);
        return 3;
    }
    if (gDebugChecks) {
        std::fprintf(stderr, "saqut-desc: created=%lld validated=%lld\n", (long long)gStats.created,
                     (long long)gStats.validated);
        if (gStats.created != gStats.validated && !anyThreadPanicked())
            return 4;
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
    if (saqut::compiler::compilerMutation() == 234) { // mutation 234: `printf`, no room checked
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
void print_f64(double v) {
    char text[64];
    printLine(text, std::snprintf(text, sizeof text, "%.17g", v));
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
    auto result = std::to_chars(b, b + sizeof b, v);
    return newString(b, result.ptr - b);
}
// string -> double (DECISIONS.md K-79): the whole text must be `-? digits [. digits] [e [+-]
// digits]` (digits before or after the point); anything else panics (PANIC_NUMBER_FORMAT), and so
// does a value that is too large for a double (PANIC_NUMBER_RANGE). Hexadecimal floats, `inf`,
// `nan`,
// `+` and spaces are not part of the syntax. A panic is reported at (file, line, column): the `as`.
double rt_string_to_f64(void *text, void *file, int32_t line, int32_t column) {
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
        rt_panic_at(file, PANIC_NUMBER_FORMAT, line, column);
    if (i < n && (p[i] == 'e' || p[i] == 'E')) {
        ++i;
        if (i < n && (p[i] == '+' || p[i] == '-'))
            ++i;
        if (digits() == 0)
            rt_panic_at(file, PANIC_NUMBER_FORMAT, line, column);
    }
    if (i != n)
        rt_panic_at(file, PANIC_NUMBER_FORMAT, line, column);
    std::string whole_text(p, (size_t)n);
    double value = std::strtod(whole_text.c_str(), nullptr);
    if (std::isinf(value))
        rt_panic_at(file, PANIC_NUMBER_RANGE, line, column);
    return value;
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

// Tests only: an extra runtime symbol (the sqt test driver registers its probe primitive).
void registerSymbol(const char *name, void *address) {
    const_cast<std::vector<std::pair<const char *, void *>> &>(symbols()).push_back(
        {name, address});
}

const std::vector<std::pair<const char *, void *>> &symbols() {
    static std::vector<std::pair<const char *, void *>> s = {
        {"rt_panic", (void *)&rt_panic},
        {"rt_panic_at", (void *)&rt_panic_at},
        {"rt_new", (void *)&rt_new},
        {"rt_release_dead", (void *)&rt_release_dead},
        {"rt_cc_candidate", (void *)&rt_cc_candidate},
        {"rt_handle_retain", (void *)&rt_handle_retain},
        {"rt_frozen_retain", (void *)&rt_frozen_retain},
        {"rt_frozen_release", (void *)&rt_frozen_release},
        {"rt_handle_release", (void *)&rt_handle_release},
        {"rt_handle_destroy", (void *)&rt_handle_destroy},
        {"rt_channel_new", (void *)&rt_channel_new},
        {"rt_channel_send", (void *)&rt_channel_send},
        {"rt_channel_receive", (void *)&rt_channel_receive},
        {"rt_channel_received", (void *)&rt_channel_received},
        {"rt_channel_close", (void *)&rt_channel_close},
        {"rt_channel_length", (void *)&rt_channel_length},
        {"rt_channel_capacity", (void *)&rt_channel_capacity},
        {"rt_mutex_new", (void *)&rt_mutex_new},
        {"rt_mutex_lock", (void *)&rt_mutex_lock},
        {"rt_mutex_get", (void *)&rt_mutex_get},
        {"rt_mutex_unlock", (void *)&rt_mutex_unlock},
        {"rt_mutex_enter", (void *)&rt_mutex_enter},
        {"rt_mutex_leave", (void *)&rt_mutex_leave},
        {"rt_atomic_new", (void *)&rt_atomic_new},
        {"rt_held_enter", (void *)&rt_held_enter},
        {"rt_held_set", (void *)&rt_held_set},
        {"rt_held_leave", (void *)&rt_held_leave},
        {"rt_bits_of_f64", (void *)&rt_bits_of_f64},
        {"rt_f64_of_bits", (void *)&rt_f64_of_bits},
        {"rt_string_immortalize", (void *)&rt_string_immortalize},
        {"rt_isolate_globals", (void *)&rt_isolate_globals},
        {"rt_spawn", (void *)&rt_spawn},
        {"rt_spawn_with", (void *)&rt_spawn_with},
        {"rt_callback_with", (void *)&rt_callback_with},
        {"rt_wait_threads", (void *)&rt_wait_threads},
        {"rt_transfer_check", (void *)&rt_transfer_check},
        {"rt_share_freeze", (void *)&rt_share_freeze},
        {"rt_deep_copy", (void *)&rt_deep_copy},
        {"rt_deep_copy_crossing", (void *)&rt_deep_copy_crossing},
        {"rt_cpu_count", (void *)&rt_cpu_count},
        {"rt_set_max_running", (void *)&rt_set_max_running},
        {"rt_max_running", (void *)&rt_max_running},
        {"rt_set_preemption", (void *)&rt_set_preemption},
        {"rt_yield", (void *)&rt_yield},
        {"rt_yield_preempted", (void *)&rt_yield_preempted},
        {"rt_park", (void *)&rt_park},
        {"rt_unpark", (void *)&rt_unpark},
        {"rt_join", (void *)&rt_join},
        {"rt_sleep", (void *)&rt_sleep},
        {"rt_thread_self", (void *)&rt_thread_self},
        {"rt_thread_alive", (void *)&rt_thread_alive},
        {"rt_thread_count", (void *)&rt_thread_count},
        {"rt_test_block", (void *)&rt_test_block},
        {"rt_cc_collect", (void *)&rt_cc_collect},
        {"rt_cc_set_mode", (void *)&rt_cc_set_mode},
        {"rt_cc_stat", (void *)&rt_cc_stat},
        {"rt_weak_new", (void *)&rt_weak_new},
        {"rt_weak_get", (void *)&rt_weak_get},
        {"rt_desc_weakbox", (void *)&rt_desc_weakbox},
        {"rt_string_concat", (void *)&rt_string_concat},
        {"rt_string_eq", (void *)&rt_string_eq},
        {"rt_array_new", (void *)&rt_array_new},
        {"rt_array_new_zero", (void *)&rt_array_new_zero},
        {"rt_array_new_uninit", (void *)&rt_array_new_uninit},
        {"rt_array_grow", (void *)&rt_array_grow},
        {"rt_array_reserve", (void *)&rt_array_reserve},
        {"memchr", (void *)((void *(*)(void *, int, size_t))::memchr)},
        {"rt_table_functions", (void *)&rt_table_functions},
        {"rt_desc_string", (void *)&rt_desc_string},
        {"print_i64", (void *)&print_i64},
        {"print_u64", (void *)&print_u64},
        {"print_f64", (void *)&print_f64},
        {"print_bool", (void *)&print_bool},
        {"print_str", (void *)&print_str},
        {"rt_print", (void *)&rt_print},
        {"rt_println", (void *)&rt_println},
        {"rt_i64_to_string", (void *)&rt_i64_to_string},
        {"rt_f64_to_string", (void *)&rt_f64_to_string},
        {"rt_string_to_f64", (void *)&rt_string_to_f64},
        {"rt_bool_to_string", (void *)&rt_bool_to_string},
        {"sqrt", (void *)static_cast<double (*)(double)>(&std::sqrt)},
        {"rt_argc", (void *)&rt_argc},
        {"rt_arg", (void *)&rt_arg},
#ifdef SAQUT_EXPERIMENT
        {"rt_exp_retain", (void *)&rt_exp_retain},
        {"rt_exp_release", (void *)&rt_exp_release},
#endif
    };
    return s;
}

} // namespace saqut::rt
