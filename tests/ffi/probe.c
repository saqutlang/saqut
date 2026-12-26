// The C library of tests/ffi.sh: every type an `extern` block can name, argument lists that spill
// to the stack, out parameters, arrays, strings and a function that needs a deep stack.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

int probe_version(void) { return 1; }

bool probe_not(bool v) { return !v; }
uint8_t probe_byte(uint8_t v) { return v; }
int32_t probe_int(int32_t v) { return v; }
uint32_t probe_uint(uint32_t v) { return v; }
int64_t probe_long(int64_t v) { return v; }
uint64_t probe_ulong(uint64_t v) { return v; }
double probe_double(double v) { return v; }
float probe_f32(float v) { return v; }
int8_t probe_i8(int8_t v) { return v; }
int16_t probe_i16(int16_t v) { return v; }
uint16_t probe_u16(uint16_t v) { return v; }
long probe_c_long(long v) { return v; }
unsigned long probe_c_ulong(unsigned long v) { return v; }
size_t probe_size_t(size_t v) { return v; }

// Narrow results with other bits set in the register above them.
__attribute__((noinline)) int64_t probe_wide(int64_t v) { return v; }

// Ten integers and ten reals: four integers and two reals arrive on the stack. The weights show
// an argument in the wrong place.
long probe_many_integers(int a, long b, unsigned c, uint8_t d, int8_t e, int16_t f, uint16_t g,
                         bool h, size_t i, int j) {
    return a + 2 * b + 3L * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * (long)i + 10 * j;
}
double probe_many_reals(double a, double b, double c, double d, double e, double f, double g,
                        double h, double i, float j) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}
double probe_mixed(int a, double b, long c, float d, int e, double f, int g, double h, int i,
                   double j, int k, double l, int m, double n, int o, double p, float q, int r,
                   double s) {
    double x[] = {a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r, s};
    double sum = 0;
    for (int at = 0; at < 19; ++at)
        sum += (at + 1) * x[at];
    return sum;
}

// An aligned local: gcc relies on the stack being 16-aligned at the call.
int probe_aligned(int a, int b, int c, int d, int e, int f, int g) {
    (void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g;
    return ((uintptr_t)__builtin_frame_address(0) & 15) == 0;
}

void probe_outs(bool *a, uint8_t *b, int *c, unsigned *d, long *e, uint64_t *f, double *g, float *h,
                int8_t *i, int16_t *j, uint16_t *k) {
    *a = !*a;
    *b += 1, *c += 1, *d += 1, *e += 1, *f += 1;
    *g *= 2, *h *= 2;
    *i -= 1, *j -= 1, *k += 1;
}
int probe_divide(int a, int b, int *quotient, int *rest) {
    if (b == 0)
        return 0;
    *quotient = a / b;
    *rest = a % b;
    return 1;
}

long probe_sum_bytes(const uint8_t *data, size_t length) {
    long sum = data == NULL ? -1 : 0;
    for (size_t i = 0; i < length; ++i)
        sum += data[i];
    return sum;
}
void probe_fill_bytes(uint8_t *data, int length) {
    for (int i = 0; i < length; ++i)
        data[i] = (uint8_t)(i % 251);
}
void probe_double_ints(int *data, int length) {
    for (int i = 0; i < length; ++i)
        data[i] *= 2;
}
long probe_sum_longs(const long *data, const uint64_t *more, const unsigned *last, int length) {
    long sum = 0;
    for (int i = 0; i < length; ++i)
        sum += data[i] + (long)more[i] + last[i];
    return sum;
}
void probe_halve(double *data, int length) {
    for (int i = 0; i < length; ++i)
        data[i] /= 2;
}

size_t probe_strlen(const char *text) { return strlen(text); }
const char *probe_greeting(void) { return "Merhaba dünya, ışık ğüşiöç"; }
const char *probe_echo(const char *text) { return text; }
const char *probe_echo_maybe(const char *text) { return text; }
const char *probe_null(void) { return NULL; }
int probe_is_null(const char *text) { return text == NULL; }

// Uses about `kilobytes` KiB of stack.
__attribute__((noinline)) int probe_deep(int kilobytes) {
    volatile char block[1024];
    for (int i = 0; i < 1024; i += 64)
        block[i] = 1;
    if (kilobytes <= 1)
        return block[0];
    return probe_deep(kilobytes - 1) + block[64];
}

// What several threads share is behind this lock, which ThreadSanitizer sees; the library itself
// is not instrumented. Text of shared state is returned in a copy of the calling thread.
#include <pthread.h>
static pthread_mutex_t shared = PTHREAD_MUTEX_INITIALIZER;

static long counted;
long probe_count(long add) {
    pthread_mutex_lock(&shared);
    long now = counted += add;
    pthread_mutex_unlock(&shared);
    return now;
}

// Works long enough for other threads to be asked to run meanwhile.
long probe_busy(long rounds) {
    volatile long sum = 0;
    for (long i = 0; i < rounds; ++i)
        sum += 1;
    return sum;
}

// Error information tied to the OS thread, as `errno` and `SDL_GetError` are.
static __thread long last_error;

int probe_fail(long code) {
    last_error = code;
    return 0;
}
long probe_last_error(void) { return last_error; }

// Boxes, the handles of the tests: opened with a number, closed once; what was closed is kept in
// order, a second close of the same box is counted.
#include <stdio.h>
#include <stdlib.h>

struct box {
    int tag;
    int open;
    struct box *held; // the next of the boxes the library still holds (`hold`)
    int listed;
};
static char closed_tags[4096];
static int double_closes;
static struct box shared_box = {99, 1, NULL, 0};

// A box that is closed (kept, so that a second close is seen) or that a test leaves open on purpose
// stays reachable, so the leak checker does not count it. Every other box that stays open is one.
static struct box *held_boxes;
static void hold(struct box *box) { // under `shared`
    if (box->listed)
        return;
    box->listed = 1;
    box->held = held_boxes;
    held_boxes = box;
}
// The test leaves this box open: that is what it looks at.
void probe_leave_open(struct box *box) {
    if (box == NULL)
        return;
    pthread_mutex_lock(&shared);
    hold(box);
    pthread_mutex_unlock(&shared);
}
struct box *probe_open(int tag) {
    if (tag < 0)
        return NULL;
    struct box *made = malloc(sizeof *made);
    made->tag = tag;
    made->open = 1;
    made->listed = 0;
    return made;
}
struct box *probe_same(void) { return &shared_box; }
// The pointer it is given: a second struct for the same handle.
struct box *probe_again(struct box *box) { return box; }
int probe_tag(struct box *box) { return box == NULL ? -1 : box->tag; }
void probe_close(struct box *box) {
    if (box == &shared_box)
        return;
    pthread_mutex_lock(&shared);
    if (!box->open) {
        double_closes += 1;
    } else {
        box->open = 0; // kept allocated, so that a second close is seen
        hold(box);
        size_t used = strlen(closed_tags);
        snprintf(closed_tags + used, sizeof closed_tags - used, "%d;", box->tag);
    }
    pthread_mutex_unlock(&shared);
}
const char *probe_closed(void) {
    static __thread char copy[sizeof closed_tags];
    pthread_mutex_lock(&shared);
    strcpy(copy, closed_tags);
    pthread_mutex_unlock(&shared);
    return copy;
}
void probe_forget_closed(void) {
    pthread_mutex_lock(&shared);
    closed_tags[0] = 0;
    pthread_mutex_unlock(&shared);
}
int probe_double_closes(void) {
    pthread_mutex_lock(&shared);
    int count = double_closes;
    pthread_mutex_unlock(&shared);
    return count;
}

// The same boxes under a second handle type, for a closer that fails.
struct box *probe_open_bad(int tag) { return probe_open(tag); }
int probe_tag_bad(struct box *box) { return probe_tag(box); }
void probe_leave_open_bad(struct box *box) { probe_leave_open(box); }
void probe_close_bad(struct box *box) { probe_close(box); }

// Text the caller owns (`frees`), and how many were given back.
static int given_back;
char *probe_made(int number) {
    if (number < 0)
        return NULL;
    char *text = malloc(32);
    snprintf(text, 32, "made %d", number);
    return text;
}
void probe_give_back(char *text) {
    __atomic_add_fetch(&given_back, 1, __ATOMIC_RELAXED);
    free(text);
}
int probe_given_back(void) { return given_back; }
char *probe_made_or(int number) { return probe_made(number); }

// A call that returns only when another thread has raised the flag (or gives up after a while):
// with one worker that thread can only run if something stands in for the caller's.
#include <dirent.h>
#include <time.h>

static int flags[8];
static double seconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec + now.tv_nsec * 1e-9;
}
int probe_wait_for(int flag) {
    double limit = seconds() + 5;
    while (!__atomic_load_n(&flags[flag], __ATOMIC_ACQUIRE))
        if (seconds() > limit)
            return 0;
    return 1;
}
void probe_raise(int flag) { __atomic_store_n(&flags[flag], 1, __ATOMIC_RELEASE); }

// The OS threads of the process.
int probe_os_threads(void) {
    DIR *tasks = opendir("/proc/self/task");
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(tasks)) != NULL)
        count += entry->d_name[0] != '.';
    closedir(tasks);
    return count;
}

// A pool of a few addresses that hands a released one out again at once, as malloc does.
#include <sched.h>

struct slot {
    int busy;
    int owner;
};
static struct slot pool[3];

struct slot *probe_pool_take(int owner) {
    struct slot *taken = NULL;
    pthread_mutex_lock(&shared);
    for (int i = 0; i < 3 && taken == NULL; ++i)
        if (!__atomic_load_n(&pool[i].busy, __ATOMIC_ACQUIRE)) {
            pool[i].owner = owner;
            __atomic_store_n(&pool[i].busy, 1, __ATOMIC_RELEASE);
            taken = &pool[i];
        }
    pthread_mutex_unlock(&shared);
    return taken;
}
int probe_pool_owner(struct slot *slot) {
    pthread_mutex_lock(&shared);
    int owner = slot->owner;
    pthread_mutex_unlock(&shared);
    return owner;
}
// Releases the slot and stays in C until another thread has it (or for a while): the address is
// given out again while its last owner is still here.
void probe_pool_give(struct slot *slot) {
    __atomic_store_n(&slot->busy, 0, __ATOMIC_RELEASE);
    for (int i = 0; i < 1000 && !__atomic_load_n(&slot->busy, __ATOMIC_ACQUIRE); ++i)
        sched_yield();
}
// The same, staying in C until `flag` is raised: `released` is raised once the slot is free.
void probe_pool_give_and_wait(struct slot *slot, int released, int flag) {
    __atomic_store_n(&slot->busy, 0, __ATOMIC_RELEASE);
    probe_raise(released);
    probe_wait_for(flag);
}

// `sqlite3_open` in small: the box comes through an `out` parameter, the result is a status. A
// negative tag leaves NULL there.
int probe_open_out(int tag, struct box **made) {
    *made = probe_open(tag);
    return tag < 0 ? 1 : 0;
}
void probe_open_two(struct box **first, struct box **second) {
    *first = probe_open(91);
    *second = probe_open(92);
}
// Writes nothing: what was in the parameter before the call stays.
int probe_saw_null(struct box **made) { return *made == NULL; }
int probe_open_out_maybe(int tag, struct box **made) { return probe_open_out(tag, made); }

// Calls that give several handles, one of them NULL: what was given besides it.
void probe_open_half(struct box **first, struct box **second) {
    *first = probe_open(31);
    *second = NULL;
}
void probe_open_other_half(struct box **first, struct box **second) {
    *first = NULL;
    *second = probe_open(32);
}
struct box *probe_box_and_null(struct box **none) {
    *none = NULL;
    return probe_open(33);
}
struct box *probe_null_and_boxes(struct box **first, struct box **second) {
    *first = probe_open(34);
    *second = probe_open(35);
    return NULL;
}
const char *probe_null_text_and_box(struct box **made) {
    *made = probe_open(36);
    return NULL;
}

// The layouts of tests/ffi/layouts.sqt, generated once: for every struct, `check` compares all the
// bytes it is given (the padding too) with what the C compiler lays out, `fill` writes it, `give`
// returns it from C's memory and `sizeof` tells its size.
struct gap {
    uint8_t a;
    double b;
    uint8_t c;
};
static void expect_gap(struct gap *v) {
    memset(v, 0, sizeof *v);
    (*v).a = 200;
    (*v).b = 1.5;
    (*v).c = 7;
}
int probe_check_gap(const struct gap *v) {
    struct gap expected;
    expect_gap(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_gap(struct gap *v) { expect_gap(v); }
struct gap *probe_give_gap(void) {
    static struct gap kept;
    expect_gap(&kept);
    return &kept;
}
size_t probe_sizeof_gap(void) { return sizeof(struct gap); }
struct mix {
    int8_t a;
    int16_t b;
    uint8_t c;
    int32_t d;
    bool e;
    int64_t f;
    uint8_t g;
};
static void expect_mix(struct mix *v) {
    memset(v, 0, sizeof *v);
    (*v).a = -5;
    (*v).b = -300;
    (*v).c = 9;
    (*v).d = -70000;
    (*v).e = true;
    (*v).f = -5000000000L;
    (*v).g = 3;
}
int probe_check_mix(const struct mix *v) {
    struct mix expected;
    expect_mix(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_mix(struct mix *v) { expect_mix(v); }
struct mix *probe_give_mix(void) {
    static struct mix kept;
    expect_mix(&kept);
    return &kept;
}
size_t probe_sizeof_mix(void) { return sizeof(struct mix); }
struct three {
    uint8_t a;
    uint8_t b;
    uint8_t c;
};
static void expect_three(struct three *v) {
    memset(v, 0, sizeof *v);
    (*v).a = 1;
    (*v).b = 2;
    (*v).c = 3;
}
int probe_check_three(const struct three *v) {
    struct three expected;
    expect_three(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_three(struct three *v) { expect_three(v); }
struct three *probe_give_three(void) {
    static struct three kept;
    expect_three(&kept);
    return &kept;
}
size_t probe_sizeof_three(void) { return sizeof(struct three); }
struct pair {
    struct three x;
    struct three y;
    int16_t z;
};
static void expect_pair(struct pair *v) {
    memset(v, 0, sizeof *v);
    (*v).x.a = 1;
    (*v).x.b = 2;
    (*v).x.c = 3;
    (*v).y.a = 1;
    (*v).y.b = 2;
    (*v).y.c = 3;
    (*v).z = 1234;
}
int probe_check_pair(const struct pair *v) {
    struct pair expected;
    expect_pair(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_pair(struct pair *v) { expect_pair(v); }
struct pair *probe_give_pair(void) {
    static struct pair kept;
    expect_pair(&kept);
    return &kept;
}
size_t probe_sizeof_pair(void) { return sizeof(struct pair); }
struct rect {
    float x;
    float y;
    float w;
    float h;
};
static void expect_rect(struct rect *v) {
    memset(v, 0, sizeof *v);
    (*v).x = 1.5;
    (*v).y = -2.25;
    (*v).w = 3.0;
    (*v).h = 4.5;
}
int probe_check_rect(const struct rect *v) {
    struct rect expected;
    expect_rect(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_rect(struct rect *v) { expect_rect(v); }
struct rect *probe_give_rect(void) {
    static struct rect kept;
    expect_rect(&kept);
    return &kept;
}
size_t probe_sizeof_rect(void) { return sizeof(struct rect); }
struct wide {
    uint16_t a;
    float b;
    uint8_t c;
    unsigned long d;
    size_t e;
    uint32_t f;
    uint64_t g;
    long h;
    double i;
    bool j;
};
static void expect_wide(struct wide *v) {
    memset(v, 0, sizeof *v);
    (*v).a = 65000;
    (*v).b = 0.5;
    (*v).c = 8;
    (*v).d = 4000000000L;
    (*v).e = 12;
    (*v).f = 3000000000;
    (*v).g = 9000000000L;
    (*v).h = -9L;
    (*v).i = -0.125;
    (*v).j = true;
}
int probe_check_wide(const struct wide *v) {
    struct wide expected;
    expect_wide(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_wide(struct wide *v) { expect_wide(v); }
struct wide *probe_give_wide(void) {
    static struct wide kept;
    expect_wide(&kept);
    return &kept;
}
size_t probe_sizeof_wide(void) { return sizeof(struct wide); }
struct tail {
    struct gap inner;
    uint8_t after;
};
static void expect_tail(struct tail *v) {
    memset(v, 0, sizeof *v);
    (*v).inner.a = 200;
    (*v).inner.b = 1.5;
    (*v).inner.c = 7;
    (*v).after = 42;
}
int probe_check_tail(const struct tail *v) {
    struct tail expected;
    expect_tail(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_tail(struct tail *v) { expect_tail(v); }
struct tail *probe_give_tail(void) {
    static struct tail kept;
    expect_tail(&kept);
    return &kept;
}
size_t probe_sizeof_tail(void) { return sizeof(struct tail); }
struct deep {
    uint8_t first;
    struct pair pair;
    uint8_t mid;
    struct tail tail;
    struct three three;
    int16_t last;
};
static void expect_deep(struct deep *v) {
    memset(v, 0, sizeof *v);
    (*v).first = 11;
    (*v).pair.x.a = 1;
    (*v).pair.x.b = 2;
    (*v).pair.x.c = 3;
    (*v).pair.y.a = 1;
    (*v).pair.y.b = 2;
    (*v).pair.y.c = 3;
    (*v).pair.z = 1234;
    (*v).mid = 12;
    (*v).tail.inner.a = 200;
    (*v).tail.inner.b = 1.5;
    (*v).tail.inner.c = 7;
    (*v).tail.after = 42;
    (*v).three.a = 1;
    (*v).three.b = 2;
    (*v).three.c = 3;
    (*v).last = -1;
}
int probe_check_deep(const struct deep *v) {
    struct deep expected;
    expect_deep(&expected);
    return memcmp(v, &expected, sizeof expected) == 0;
}
void probe_fill_deep(struct deep *v) { expect_deep(v); }
struct deep *probe_give_deep(void) {
    static struct deep kept;
    expect_deep(&kept);
    return &kept;
}
size_t probe_sizeof_deep(void) { return sizeof(struct deep); }

// Writes into what it is given: saQut must not see it unless the parameter is `out`.
void probe_scribble(struct three *v) { v->a = v->b = v->c = 77; }
void probe_grow(struct rect *v) { v->w += 1, v->h += 2; }
int probe_rect_area(const struct rect *v) { return v == NULL ? -1 : (int)(v->w * v->h); }
void probe_grow_maybe(struct rect *v) {
    if (v != NULL)
        probe_grow(v);
}
struct rect *probe_same_rect(struct rect *v) { return v; }
struct rect *probe_no_rect(void) { return NULL; }
// A rect the caller gives back with `probe_give_back`.
struct rect *probe_new_rect(float w) {
    struct rect *made = malloc(sizeof *made);
    *made = (struct rect){0, 0, w, 1};
    return made;
}
static struct rect kept_rect = {0, 0, 1, 1};
struct rect *probe_kept_rect(void) { return &kept_rect; }
void probe_change_kept_rect(void) { kept_rect.w += 100; }
struct rect *probe_rect_and_no_box(struct box **made) {
    *made = probe_open(37);
    return NULL;
}
void probe_rect_and_null_box(struct rect *v, struct box **made, struct box **none) {
    v->w = 100;
    *made = probe_open(38);
    *none = NULL;
}
struct narrow {
    int8_t small;
    uint16_t port;
};
int probe_narrow_struct(const struct narrow *v) { return v->small + v->port; }

// A union as `SDL_Event` is: a tag and members that lie over each other.
union event {
    uint32_t type;
    struct {
        uint32_t type;
        uint32_t stamp;
        int32_t key;
    } key;
    struct {
        uint32_t type;
        uint32_t stamp;
        float x, y;
    } motion;
    uint8_t padding[64];
};
size_t probe_event_size(void) { return sizeof(union event); }
int probe_next_event(int which, union event *made) {
    if (which == 0)
        return 0;
    memset(made, 0xAB, sizeof *made);
    made->type = which;
    made->key.stamp = 1000 + which;
    if (which == 1)
        made->key.key = -42;
    else
        made->motion.x = 1.5f, made->motion.y = 2.5f;
    return 1;
}
// 1 when `sent` is the key event with every other byte zero.
int probe_is_key(const union event *sent) {
    union event expected;
    memset(&expected, 0, sizeof expected);
    expected.key.type = 1;
    expected.key.stamp = 5;
    expected.key.key = -7;
    return memcmp(sent, &expected, sizeof expected) == 0;
}
// The bytes of a union of an integer and a float, as C sees them.
union number {
    uint32_t bits;
    float real;
};
uint32_t probe_bits(const union number *value) { return value->bits; }
uint32_t probe_bits_of_real(const union number *value) { return value->bits; }
// Members at offsets no natural layout gives.
struct __attribute__((packed)) odd {
    uint8_t a;
    uint32_t b;
    uint16_t c;
    double d;
};
int probe_check_odd(const struct odd *v) {
    struct odd expected = {1, 2, 3, 4.5};
    return sizeof expected == 15 && memcmp(v, &expected, sizeof expected) == 0;
}
struct around {
    struct odd inner;
    uint8_t after;
};
int probe_check_around(const struct around *v) {
    struct around expected = {{1, 2, 3, 4.5}, 9};
    return memcmp(v, &expected, sizeof expected) == 0;
}
struct large {
    uint32_t first;
    uint8_t rest[1048572];
};
void probe_touch_large(struct large *v) { v->rest[sizeof v->rest - 1] = 9; }

// Structs that hold text, as `MYSQL_FIELD` does.
struct named {
    const char *name;
    int number;
    const char *note;
};
struct wrapped {
    uint8_t tag;
    struct named inner;
};
static char name_buffer[64];
static struct named kept_named = {name_buffer, 0, NULL};
// C's own memory, written again by every call: the texts have to be copies.
struct named *probe_named(int number) {
    if (number < 0)
        return NULL;
    snprintf(name_buffer, sizeof name_buffer, "number %d ğ", number);
    kept_named.number = number;
    kept_named.note = number % 2 ? "odd" : NULL;
    return &kept_named;
}
struct wrapped *probe_wrapped(int number) {
    static struct wrapped kept;
    kept.tag = 1;
    kept.inner = *probe_named(number);
    return &kept;
}
struct named *probe_nameless(struct box **made) {
    static struct named kept = {NULL, 5, NULL};
    *made = probe_open(39);
    return &kept;
}
// A struct the caller gives back, its text with it.
struct named *probe_new_named(int number) {
    if (number < 0)
        return NULL;
    struct named *made = malloc(sizeof *made);
    char *name = malloc(32);
    snprintf(name, 32, "new %d", number);
    *made = (struct named){name, number, NULL};
    return made;
}
void probe_give_named(struct named *value) {
    free((char *)value->name);
    free(value);
    probe_give_back(NULL);
}

// -1 for NULL, else the sum: an optional array.
long probe_sum_or_null(const int *data, int length) {
    if (data == NULL)
        return -1;
    long sum = 0;
    for (int i = 0; i < length; ++i)
        sum += data[i];
    return sum;
}
void probe_fill_or_skip(uint8_t *data, int length) {
    if (data != NULL)
        probe_fill_bytes(data, length);
}

// A box the library keeps for itself, as `sqlite3_db_handle` or `SDL_GetRenderer` return theirs;
// `probe_library_box` hands the same address out as the caller's.
static struct box library_box = {77, 1, NULL, 0};
struct box *probe_borrow(void) { return &library_box; }
struct box *probe_library_box(void) { return &library_box; }

// The thread `main` of the process: what SDL and other libraries want their calls on.
#include <sys/syscall.h>
#include <unistd.h>
bool probe_on_main_thread(void) { return syscall(SYS_gettid) == getpid(); }
int probe_flag(int flag) { return __atomic_load_n(&flags[flag], __ATOMIC_ACQUIRE); }

// Raises `flag` and never returns: the program has to end around it.
void probe_hang(int flag) {
    probe_raise(flag);
    for (;;)
        pause();
}
// Waits for `release`, after telling that it is inside C.
int probe_enter_and_wait(int entered, int release) {
    probe_raise(entered);
    return probe_wait_for(release);
}

// Handles that C keeps, at any address: nothing is read through them.
void *probe_address(long n) { return (void *)n; }
void *probe_take_address(long n) { return (void *)n; } // the same, declared as the caller's
long probe_address_of(const void *p) { return (long)p; }
struct box *probe_library_lid(void) { return &library_box; } // `library_box` under another type
// The resident memory of the process, to see that the runtime keeps nothing per address.
#include <stdio.h>
long probe_resident_kb(void) {
    long pages = 0, resident = 0;
    FILE *file = fopen("/proc/self/statm", "r");
    if (file == NULL || fscanf(file, "%ld %ld", &pages, &resident) != 2)
        resident = 0;
    if (file != NULL)
        fclose(file);
    return resident * (sysconf(_SC_PAGESIZE) / 1024);
}
