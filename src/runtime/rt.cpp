#include "runtime/rt.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace saqut::rt {

namespace {

int64_t gLive = 0; // isolate-yerel; atomik değil
bool gChecks = false;
DebugStats gStats{0, 0};
std::vector<std::string> gArgs;

struct StrHdr {
    int64_t rc;
    const TypeDesc *desc;
    int64_t len;
    unsigned char bytes[];
};
struct ArrHdr {
    int64_t rc;
    const TypeDesc *desc;
    int64_t len, cap;
    void *data;
};
static_assert(offsetof(StrHdr, bytes) == 24 && sizeof(ArrHdr) == 40);

// Ölü nesne listesi ve boşaltma bayrağı.
// NOT: Şimdilik thread'e yerel. Goroutine'ler geldiğinde bu ikili goroutine
// bağlamına taşınacak (her goroutine kendi listesini kendi stack'inde boşaltır).
thread_local void *tDeadHead = nullptr;
thread_local bool tDraining = false;

[[noreturn]] void badHeader(const void *obj, const char *when) {
    std::fflush(stdout);
    std::fprintf(stderr, "saqut runtime: desc doğrulanamadı (%s) nesne=%p\n", when, obj);
    std::fflush(stderr);
    _exit(102);
}

void checkDesc(const TypeDesc *d, const void *obj, const char *when) {
    if (!d || d->version != TYPEDESC_VERSION || d->kind < KIND_OBJ || d->kind > KIND_STRING) badHeader(obj, when);
}

} // namespace

const char *panicMessage(int32_t code) {
    switch (code) {
    case PANIC_BOUNDS: return "dizi sınırı aşıldı";
    case PANIC_OVERFLOW: return "tamsayı taşması";
    case PANIC_DIV_ZERO: return "sıfıra bölme veya INT_MIN / -1";
    case PANIC_UNWRAP: return "boş opt açıldı (opt_unwrap)";
    case PANIC_CONV: return "dönüşümde değer hedef tipe sığmıyor";
    case PANIC_SHIFT: return "kaydırma miktarı bit genişliğinden büyük";
    case PANIC_CAPACITY: return "geçersiz dizi kapasitesi";
    case PANIC_OOM: return "bellek yetersiz";
    default: return "bilinmeyen panic";
    }
}

void setProgramArgs(std::vector<std::string> args) { gArgs = std::move(args); }
int64_t liveAllocations() { return gLive; }
void setDebugChecks(bool on) { gChecks = on; }
DebugStats debugStats() { return gStats; }

extern "C" {

// string tipinin tek tanımlayıcısı (runtime'ın da string üretebilmesi için burada)
extern const TypeDesc rt_desc_string;
const TypeDesc rt_desc_string = {TYPEDESC_VERSION, KIND_STRING, "string", (int64_t)sizeof(StrHdr), nullptr,
                                 nullptr, CODE_U8, 0, nullptr, 1};

[[noreturn]] void rt_panic(int32_t code, const char *file, int32_t line, int32_t col) {
    std::fflush(stdout);
    std::fprintf(stderr, "panic: %s at %s:%d:%d\n", panicMessage(code), file ? file : "<bilinmiyor>", line, col);
    std::fflush(stderr);
    _exit(101);
}

void *rt_alloc(int64_t size) {
    if (size <= 0) size = 1;
    void *p = std::malloc((size_t)size);
    if (!p) rt_panic(PANIC_OOM, nullptr, 0, 0);
    ++gLive;
    return p;
}

void rt_free(void *p) {
    if (!p) return;
    --gLive;
    std::free(p);
}

// Yeni heap nesnesi: rc = 1 (sahipli), desc yazılı. Tüm heap nesneleri buradan doğar.
void *rt_new(const TypeDesc *desc, int64_t size) {
    if (gChecks) {
        checkDesc(desc, nullptr, "oluşturma");
        ++gStats.created;
    }
    auto *h = static_cast<ObjHeader *>(rt_alloc(size));
    h->rc = 1;
    h->desc = desc;
    return h;
}

// Sayacı 0'a inen nesne. İlk çağrı listeyi boşaltır; boşaltma sırasında gelen iç içe
// çağrılar (drop fonksiyonlarının alan release'leri) sadece listeye ekler.
void rt_release_dead(void *obj) {
    auto *h = static_cast<ObjHeader *>(obj);
    if (gChecks) { // nesne hâlâ canlıyken (rc = 0, desc sağlam) doğrula
        if (h->rc != 0) badHeader(obj, "ölüm: rc != 0");
        checkDesc(h->desc, obj, "ölüm");
        ++gStats.validated;
    }
    h->rc = reinterpret_cast<int64_t>(tDeadHead); // rc alanı artık "sıradaki ölü"
    tDeadHead = obj;
    if (tDraining) return;
    tDraining = true;
    while (tDeadHead) {
        auto *o = static_cast<ObjHeader *>(tDeadHead);
        tDeadHead = reinterpret_cast<void *>(o->rc);
        const TypeDesc *d = o->desc;
        if (d->drop) d->drop(o);                                       // sadece alanları bırakır
        if (d->kind == KIND_ARRAY) rt_free(static_cast<ArrHdr *>(static_cast<void *>(o))->data); // veri bloğu
        rt_free(o);
    }
    tDraining = false;
}

void *rt_string_concat(void *a, void *b) {
    auto *x = static_cast<StrHdr *>(a), *y = static_cast<StrHdr *>(b);
    int64_t n = x->len + y->len;
    if (n < x->len) rt_panic(PANIC_OVERFLOW, nullptr, 0, 0);
    auto *s = static_cast<StrHdr *>(rt_new(&rt_desc_string, (int64_t)sizeof(StrHdr) + n + 1));
    s->len = n;
    std::memcpy(s->bytes, x->bytes, (size_t)x->len);
    std::memcpy(s->bytes + x->len, y->bytes, (size_t)y->len);
    s->bytes[n] = 0; // NUL: len'e dahil değil (debugger metni burada bitirir)
    return s;
}

int64_t rt_string_eq(void *a, void *b) {
    auto *x = static_cast<StrHdr *>(a), *y = static_cast<StrHdr *>(b);
    return x == y || (x->len == y->len && std::memcmp(x->bytes, y->bytes, (size_t)x->len) == 0);
}

void *rt_array_new(const TypeDesc *desc, int64_t cap) {
    if (cap < 0) rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    int64_t es = desc->elemSize;
    if (cap && es > INT64_MAX / cap) rt_panic(PANIC_OOM, nullptr, 0, 0);
    auto *a = static_cast<ArrHdr *>(rt_new(desc, (int64_t)sizeof(ArrHdr)));
    a->len = 0;
    a->cap = cap;
    a->data = cap ? rt_alloc(cap * es) : nullptr;
    return a;
}

// n elemanlı, len = cap = n, tüm baytları sıfır dizi. Sıfır, çağıran tarafından geçerli bir eleman değeri
// olduğu doğrulanmış tiplerde kullanılır (verifier). calloc ile ayrılır; elle sıfırlama döngüsü yok.
void *rt_array_new_zero(const TypeDesc *desc, int64_t n) {
    if (n < 0) rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    int64_t es = desc->elemSize;
    if (n && es > INT64_MAX / n) rt_panic(PANIC_CAPACITY, nullptr, 0, 0);
    auto *a = static_cast<ArrHdr *>(rt_new(desc, (int64_t)sizeof(ArrHdr)));
    a->len = n;
    a->cap = n;
    if (n) {
        a->data = std::calloc((size_t)n, (size_t)es);
        if (!a->data) rt_panic(PANIC_OOM, nullptr, 0, 0);
        ++gLive;
    } else a->data = nullptr;
    return a;
}

// Sadece len == cap iken çağrılır (hızlı yol inline). Veri bloğu taşınır, başlık yerinde kalır.
void rt_array_grow(void *arr) {
    auto *a = static_cast<ArrHdr *>(arr);
    int64_t es = a->desc->elemSize;
    int64_t ncap = a->cap ? a->cap * 2 : 4;
    if (ncap < a->cap || es > INT64_MAX / ncap) rt_panic(PANIC_OOM, nullptr, 0, 0);
    void *nd = rt_alloc(ncap * es);
    if (a->len) std::memcpy(nd, a->data, (size_t)(a->len * es));
    rt_free(a->data);
    a->data = nd;
    a->cap = ncap;
}

// ---- AOT girişi: derleyicinin ürettiği C `main`, saqut_main'i bunlarla sarar
// SAQUT_RT_CHECKS=1 ortam değişkeni desc denetimini açar (JIT'teki --debug ile aynı).
void rt_aot_init(int32_t argc, char **argv) {
    gArgs.clear();
    for (int i = 1; i < argc; ++i) gArgs.emplace_back(argv[i]);
    const char *e = std::getenv("SAQUT_RT_CHECKS");
    gChecks = e && e[0] == '1';
}
int32_t rt_aot_finish(int64_t ret) {
    std::fflush(stdout);
    if (gLive != 0) {
        std::fprintf(stderr, "SIZINTI: @main bittiğinde %lld canlı ayırma var\n", (long long)gLive);
        return 3;
    }
    if (gChecks) {
        std::fprintf(stderr, "saqut-desc: created=%lld validated=%lld\n", (long long)gStats.created,
                     (long long)gStats.validated);
        if (gStats.created != gStats.validated) return 4;
    }
    return (int32_t)ret;
}

// ---- .hir programlarının çıktı fonksiyonları (extern ile bildirilir)
void print_i64(int64_t v) { std::printf("%lld\n", (long long)v); }
void print_u64(uint64_t v) { std::printf("%llu\n", (unsigned long long)v); }
void print_f64(double v) { std::printf("%.17g\n", v); }
void print_bool(uint64_t v) { std::printf("%s\n", (v & 1) ? "true" : "false"); } // i1: sadece bit 0 geçerli
// ---- frontend (.sqt) yerleşikleri. Hepsi string üretirken sahipli (+1) döner.
static void *newString(const char *p, int64_t n) {
    auto *s = static_cast<StrHdr *>(rt_new(&rt_desc_string, (int64_t)sizeof(StrHdr) + n + 1));
    s->len = n;
    if (n) std::memcpy(s->bytes, p, (size_t)n);
    s->bytes[n] = 0;
    return s;
}
void rt_print(void *s) {
    auto *h = static_cast<StrHdr *>(s);
    std::fwrite(h->bytes, 1, (size_t)h->len, stdout);
}
void rt_println(void *s) {
    rt_print(s);
    std::fputc('\n', stdout);
}
void *rt_i64_to_string(int64_t v) {
    char b[32];
    int n = std::snprintf(b, sizeof b, "%lld", (long long)v);
    return newString(b, n);
}
void *rt_f64_to_string(double v) {
    char b[40];
    int n = 0;
    for (int prec = 1; prec <= 17; ++prec) { // en kısa gidiş-dönüş doğru gösterim
        n = std::snprintf(b, sizeof b, "%.*g", prec, v);
        if (std::strtod(b, nullptr) == v) break;
    }
    return newString(b, n);
}
void *rt_bool_to_string(uint64_t v) { return (v & 1) ? newString("true", 4) : newString("false", 5); }
int64_t rt_argc() { return (int64_t)gArgs.size(); }
void *rt_arg(int64_t i) {
    if (i < 0 || i >= (int64_t)gArgs.size()) rt_panic(PANIC_BOUNDS, nullptr, 0, 0);
    return newString(gArgs[(size_t)i].data(), (int64_t)gArgs[(size_t)i].size());
}

void print_str(void *s) {
    auto *h = static_cast<StrHdr *>(s);
    std::fwrite(h->bytes, 1, (size_t)h->len, stdout);
    std::fputc('\n', stdout);
}

} // extern "C"

const std::vector<std::pair<const char *, void *>> &symbols() {
    static const std::vector<std::pair<const char *, void *>> s = {
        {"rt_panic", (void *)&rt_panic},
        {"rt_new", (void *)&rt_new},
        {"rt_release_dead", (void *)&rt_release_dead},
        {"rt_string_concat", (void *)&rt_string_concat},
        {"rt_string_eq", (void *)&rt_string_eq},
        {"rt_array_new", (void *)&rt_array_new},
        {"rt_array_new_zero", (void *)&rt_array_new_zero},
        {"rt_array_grow", (void *)&rt_array_grow},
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
        {"rt_bool_to_string", (void *)&rt_bool_to_string},
        {"rt_argc", (void *)&rt_argc},
        {"rt_arg", (void *)&rt_arg},
    };
    return s;
}

} // namespace saqut::rt
