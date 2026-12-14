// saqut runtime — HeavyIR'ın indirgediği kodun çağırdığı küçük, bağımlılıksız C++ katmanı.
//
// HEAP NESNELERİ: hepsi aynı başlıkla başlar  { i64 rc, const TypeDesc *desc }
//   obj    : { rc, desc, alanlar... }
//   string : { rc, desc, i64 len, u8 bytes[len] }        (bytes başlıkla aynı blokta)
//   array  : { rc, desc, i64 len, i64 cap, ptr data }    (data ayrı blok; büyüyünce sadece
//                                                         data taşınır, referans sabit kalır)
// Debugger ve ileride heap gezgini hiçbir türü özel durum olarak ele almaz: başlıktaki
// desc her şeyi anlatır.
//
// rc < 0 (RT_IMMORTAL): statik/ölümsüz nesne (string_const). retain/release dokunmaz.
//
// İteratif drop: sayacı 0'a inen nesne rt_release_dead'e verilir. rc alanı "sıradaki ölü
// nesne" pointer'ı olarak yeniden kullanılır (intrusive liste, ek ayırma yok). desc->drop
// sadece referans alanlarını/elemanlarını release eder (onlar da listeye eklenir); belleği
// (array için data bloğu dahil) runtime verir. Stack derinliği zincir uzunluğundan bağımsız.
//
// RC atomik DEĞİL: nesneler isolate'e yereldir.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace saqut::rt {

inline constexpr int64_t RT_IMMORTAL = -1;

// ------------------------------------------------------------------ tip tanımlayıcısı
// Derleme zamanında üretilir, salt okunur bellekte durur; her heap tipi için tek.
// Biçim SÜRÜMLÜDÜR: `version` her zaman ilk alandır (ofset 0). Alan eklemek/değiştirmek
// sürümü artırır. DWARF'tan bağımsızdır; runtime'ın ihtiyacıdır (drop, eleman boyutu).
inline constexpr uint32_t TYPEDESC_VERSION = 1;

enum DescKind : uint32_t {
    KIND_OBJ = 1,     // heap, referans sayımlı
    KIND_ARRAY = 2,   // heap
    KIND_STRING = 3,  // heap
    KIND_STRUCT = 4,  // DEĞER tipi: hiçbir başlıkta görünmez; sadece alan tablolarında yerleşimi anlatır
};

// Alan / eleman tip kodu
enum TypeCode : uint32_t {
    CODE_VOID = 0,
    CODE_BOOL = 1,
    CODE_I8 = 2, CODE_I16 = 3, CODE_I32 = 4, CODE_I64 = 5,
    CODE_U8 = 6, CODE_U16 = 7, CODE_U32 = 8, CODE_U64 = 9,
    CODE_F32 = 10, CODE_F64 = 11,
    CODE_REF = 12,    // null olamayan heap referansı; `type` = hedefin tanımlayıcısı
    CODE_OPT = 13,    // null olabilen heap referansı; `type` = hedefin tanımlayıcısı
    CODE_STRUCT = 14, // gömülü değer struct'ı; `type` = struct tanımlayıcısı
    CODE_FN = 15,     // fonksiyon pointer'ı
};

enum FieldFlags : uint32_t {
    FIELD_OWNED_REF = 1, // sahip olunan referans: drop'ta release edilir (REF/OPT)
    FIELD_NULLABLE = 2,  // null olabilir (OPT)
    FIELD_HAS_REFS = 4,  // gömülü struct referans içeriyor
};

struct TypeDesc;

struct FieldDesc {
    const char *name;
    int64_t offset;       // nesnenin başından (başlık dahil) bayt
    const TypeDesc *type; // REF/OPT/STRUCT için tanımlayıcı, diğerlerinde null
    uint32_t code;        // TypeCode
    uint32_t flags;       // FieldFlags
};

struct TypeDesc {
    uint32_t version;     // = TYPEDESC_VERSION, ofset 0 (sabit)
    uint32_t kind;        // DescKind
    const char *name;     // "Node", "array<Item>", "string"
    int64_t size;         // obj/struct: tam boyut; array/string: başlık boyutu
    void (*drop)(void *); // referans alanlarını/elemanlarını bırakır; bırakacak yoksa null
    const TypeDesc *elem; // array: eleman tanımlayıcısı (REF/OPT/STRUCT ise), değilse null
    uint32_t elemCode;    // array: eleman TypeCode
    uint32_t fieldCount;  // obj/struct: alan sayısı
    const FieldDesc *fields;
    int64_t elemSize;     // array: eleman boyutu
};

// LightIR indirgemesi bu yerleşimi `rt.typedesc` / `rt.fielddesc` struct'larıyla üretir.
static_assert(offsetof(TypeDesc, version) == 0 && offsetof(TypeDesc, kind) == 4 && offsetof(TypeDesc, name) == 8 &&
              offsetof(TypeDesc, size) == 16 && offsetof(TypeDesc, drop) == 24 && offsetof(TypeDesc, elem) == 32 &&
              offsetof(TypeDesc, elemCode) == 40 && offsetof(TypeDesc, fieldCount) == 44 &&
              offsetof(TypeDesc, fields) == 48 && offsetof(TypeDesc, elemSize) == 56 && sizeof(TypeDesc) == 64);
static_assert(offsetof(FieldDesc, name) == 0 && offsetof(FieldDesc, offset) == 8 && offsetof(FieldDesc, type) == 16 &&
              offsetof(FieldDesc, code) == 24 && offsetof(FieldDesc, flags) == 28 && sizeof(FieldDesc) == 32);

// Tüm heap nesnelerinin ortak başlığı
struct ObjHeader {
    int64_t rc;
    const TypeDesc *desc;
};

enum PanicCode : int32_t {
    PANIC_BOUNDS = 1,     // dizi sınırı aşıldı
    PANIC_OVERFLOW = 2,   // tamsayı taşması
    PANIC_DIV_ZERO = 3,   // sıfıra bölme / INT_MIN / -1
    PANIC_UNWRAP = 4,     // boş opt_unwrap
    PANIC_CONV = 5,       // daraltan dönüşüm sığmadı
    PANIC_SHIFT = 6,      // kaydırma miktarı >= bit genişliği
    PANIC_CAPACITY = 7,   // negatif dizi kapasitesi
    PANIC_OOM = 8,        // bellek yetersiz
};

const char *panicMessage(int32_t code);

// Program argümanları (frontend'in `main(string[] args)` köprüsü rt_argc/rt_arg ile okur).
// JIT'te sürücü, AOT'de rt_aot_init(argc, argv) ayarlar. args[0] program adı DEĞİL, ilk argümandır.
void setProgramArgs(std::vector<std::string> args);

// Canlı (serbest bırakılmamış) ayırma sayısı — sızıntı testi
int64_t liveAllocations();

// Debug denetimi: her nesnenin başlığı (desc sürümü ve türü) doğumda ve ölümde doğrulanır.
// Geçersiz başlık süreci "desc doğrulanamadı" mesajıyla 102 koduyla sonlandırır.
void setDebugChecks(bool on);
struct DebugStats {
    int64_t created;   // rt_new / runtime'ın oluşturduğu heap nesneleri
    int64_t validated; // ölümde başlığı doğrulanan nesneler
};
DebugStats debugStats();

// JIT'e açılacak semboller: { isim, adres } (fonksiyonlar ve rt_desc_string verisi)
const std::vector<std::pair<const char *, void *>> &symbols();

} // namespace saqut::rt
