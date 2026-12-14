// LightIR — saqut light IR. Metin formatı uzantısı: .lir
//
//   Kod -> AST -> HeavyIR -> LightIR -> LLVM IR -> native
//
// LightIR, LLVM IR'ın SSA'sız, phi'siz, LLVM sürümünden bağımsız bir alt kümesidir.
// Her komutun LLVM'de birebir karşılığı vardır. SSA'yı LLVM kurar (mem2reg/SROA),
// tıpkı Clang'ın yaptığı gibi.
//
// Değer modeli:
//  - $isim : fonksiyon başında tipiyle bildirilen, değiştirilebilir yerel değişken
//            (LLVM'de entry'de alloca; okuma = load, atama = store)
//  - %isim : geçici değer; tek atamalı ve SADECE tanımlandığı blokta kullanılabilir
//  - %param: fonksiyon parametreleri değişmezdir ve her blokta kullanılabilir
//  - Bloklar arası taşınan her değer $değişken üzerinden gider. phi yoktur.
//
// Tasarım ilkeleri:
//  - field_get / new_array gibi yüksek seviyeli op YOK; onlar HeavyIR'ın işi.
//  - LLVM'in doğrudan sunduğu her şey (aritmetik, cmp, cast, bellek, atomic,
//    intrinsic, inline asm, attribute, DWARF) burada birebir karşılık bulur.
//  - LLVM'de zahmetli ama mekanik işler burada tek op/tek bayrak olur:
//      * `dec` tipi       -> inline i128/i256 aritmetiği (runtime çağrısı yok)
//      * `syscall`        -> hedef mimariye göre inline asm (libc yok)
//      * shadow stack     -> prolog/epilog otomatik eklenir
//      * debug konumları  -> DIBuilder ile DWARF
//  - Backend frontend'e güvenir; Verifier sadece debug amaçlı hafif kontroldür.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace saqut::lir {

using i128 = __int128;
using u128 = unsigned __int128;

// ---------------------------------------------------------------- Types

enum class TypeKind : uint8_t { Void, Int, Float, Ptr, Dec, Struct, Array, Func };

// `dec`: i128 içinde 10^DEC_SCALE ile ölçeklenmiş sabit noktalı ondalık.
//   aralık ~ ±1.7e20, 18 hane kesir. Toplama/çıkarma tek bir i128 işlemi.
inline constexpr unsigned DEC_SCALE = 18;
inline constexpr int64_t DEC_ONE = 1'000'000'000'000'000'000LL; // 10^18

class Type {
public:
    TypeKind kind;
    unsigned bits = 0;           // Int: 1..128, Float: 32/64
    std::vector<Type *> fields;  // Struct alanları / Func parametreleri
    Type *elem = nullptr;        // Array elemanı / Func dönüş tipi
    uint64_t count = 0;          // Array
    std::string name;            // Struct (boşsa yapısal/literal struct)

    explicit Type(TypeKind k, unsigned b = 0) : kind(k), bits(b) {}

    bool isVoid() const { return kind == TypeKind::Void; }
    bool isInt() const { return kind == TypeKind::Int; }
    bool isInt(unsigned b) const { return kind == TypeKind::Int && bits == b; }
    bool isFloat() const { return kind == TypeKind::Float; }
    bool isPtr() const { return kind == TypeKind::Ptr; }
    bool isDec() const { return kind == TypeKind::Dec; }
    bool isStruct() const { return kind == TypeKind::Struct; }
    bool isAggregate() const { return kind == TypeKind::Struct || kind == TypeKind::Array; }
    std::string str() const;
};

// Tipler uniqued: aynı tip her zaman aynı pointer (isimli struct'lar hariç, nominal).
class TypeContext {
public:
    TypeContext();
    Type *voidTy() { return void_; }
    Type *i1() { return intTy(1); }
    Type *i8() { return intTy(8); }
    Type *i16() { return intTy(16); }
    Type *i32() { return intTy(32); }
    Type *i64() { return intTy(64); }
    Type *i128() { return intTy(128); }
    Type *intTy(unsigned bits);
    Type *f32() { return f32_; }
    Type *f64() { return f64_; }
    Type *ptr() { return ptr_; }
    Type *dec() { return dec_; }
    Type *structTy(std::vector<Type *> fields, std::string name = "");
    Type *arrayTy(Type *elem, uint64_t count);
    Type *funcTy(Type *ret, std::vector<Type *> params);
    // İsimli struct'lar (tanım sırasıyla); printer `type %Ad = {...}` satırları için
    std::vector<Type *> namedStructs() const;

private:
    std::vector<std::unique_ptr<Type>> owned_;
    std::vector<Type *> ints_; // index = bits
    Type *void_, *f32_, *f64_, *ptr_, *dec_;
    Type *make(std::unique_ptr<Type> t);
};

// ---------------------------------------------------------------- Values

class BasicBlock;
class Function;
class Module;

enum class ValueKind : uint8_t {
    ConstInt, ConstFloat, ConstDec, ConstZero, ConstFunc, ConstBytes, ConstSizeOf, ConstOffsetOf, Global, // sabitler
    Argument, Variable, Instruction,
};

class Value {
public:
    const ValueKind vkind;
    Type *type;
    std::string name; // boşsa printer numara verir

    Value(ValueKind k, Type *t) : vkind(k), type(t) {}
    virtual ~Value() = default;
    bool isConstant() const { return vkind <= ValueKind::Global; }
};

class ConstInt : public Value {
public:
    u128 value; // bit deseni; genişlik type->bits
    ConstInt(Type *t, u128 v) : Value(ValueKind::ConstInt, t), value(v) {}
};

class ConstFloat : public Value {
public:
    double value;
    ConstFloat(Type *t, double v) : Value(ValueKind::ConstFloat, t), value(v) {}
};

class ConstDec : public Value {
public:
    i128 raw; // gerçek değer * 10^18
    ConstDec(Type *t, i128 r) : Value(ValueKind::ConstDec, t), raw(r) {}
};

// Her tip için sıfır değeri: ptr için null, struct/array için zeroinitializer.
class ConstZero : public Value {
public:
    explicit ConstZero(Type *t) : Value(ValueKind::ConstZero, t) {}
};

// Fonksiyonun adresi (ptr). Fonksiyon tabloları, callback'ler, vtable'lar için.
class ConstFunc : public Value {
public:
    Function *func;
    ConstFunc(Type *ptrTy, Function *f) : Value(ValueKind::ConstFunc, ptrTy), func(f) {}
};

// Bayt dizisi sabiti ([N x i8]); sadece global başlangıç değerlerinde (ör. string gövdesi)
class ConstBytes : public Value {
public:
    std::string bytes;
    ConstBytes(Type *t, std::string b) : Value(ValueKind::ConstBytes, t), bytes(std::move(b)) {}
};

// sizeof(T) / offsetof(T, alan): i64 sabiti; değeri LLVM DataLayout'u hesaplar
class ConstSizeOf : public Value {
public:
    Type *of;
    ConstSizeOf(Type *i64, Type *t) : Value(ValueKind::ConstSizeOf, i64), of(t) {}
};
class ConstOffsetOf : public Value {
public:
    Type *of;
    unsigned field;
    ConstOffsetOf(Type *i64, Type *t, unsigned f) : Value(ValueKind::ConstOffsetOf, i64), of(t), field(f) {}
};

enum class Linkage : uint8_t { Export, Internal, Extern };

// ---------------------------------------------------------------- Debug tipleri (DWARF)
// Dilden bağımsız, düz bir model: üst katman (HeavyIR) kendi tiplerini buna çevirir,
// backend anlamadan DWARF'a taşır. Metinde:  !N = ditype ...
struct DIType;
struct DIMember {
    std::string name;
    unsigned field;     // `layout` içindeki alan indeksi (ofseti DataLayout hesaplar)
    DIType *type;
    bool artificial = false;
};
struct DIType {
    enum class Kind : uint8_t { Basic, Struct, Pointer, FlexArray } kind;
    enum class Enc : uint8_t { Signed, Unsigned, Float, Bool, Char } enc = Enc::Signed;
    std::string name;
    unsigned bits = 0;           // Basic
    bool isClass = false;        // Struct: DW_TAG_class_type mı
    Type *layout = nullptr;      // Struct: bellek yerleşimi (LightIR struct tipi)
    std::vector<DIMember> members;
    DIType *target = nullptr;    // Pointer hedefi / FlexArray elemanı
    unsigned id = 0;             // metindeki !N
    explicit DIType(Kind k) : kind(k) {}
};

// Global değişken / sabit veri. Değer olarak adresi (ptr) temsil eder.
class Global : public Value {
public:
    Type *valueType;             // bellekteki tip
    std::vector<uint8_t> bytes;  // ham başlangıç verisi (valueType = [N x i8])
    std::vector<Value *> elems;  // eleman eleman başlangıç (array/struct sabitleri)
    Value *init = nullptr;       // tek skaler başlangıç
    bool isConstant = false;     // salt okunur (.rodata)
    std::string section;         // özel bölüm (ör. ".saqut_debug"); boş = varsayılan
    Linkage linkage = Linkage::Internal;
    unsigned align = 0;

    Global(Type *ptrTy, Type *vt, std::string n) : Value(ValueKind::Global, ptrTy), valueType(vt) { name = std::move(n); }
};

class Argument : public Value {
public:
    Function *parent;
    unsigned index;
    Argument(Type *t, Function *f, unsigned i) : Value(ValueKind::Argument, t), parent(f), index(i) {}
};

// Kaynak konumu: Module::files tablosuna 1 tabanlı indeks + satır + sütun (0 = yok)
struct SrcLoc {
    unsigned file = 0, line = 0, col = 0;
    bool valid() const { return file && line; }
};

// $değişken: operand olarak kullanıldığında o noktadaki değeri okunur (load).
class Variable : public Value {
public:
    Function *parent;
    Value *init = nullptr; // opsiyonel başlangıç (sabit, parametre veya global)
    DIType *dbgType = nullptr;  // debug tipi (null = LightIR tipinden)
    std::string dbgName;        // kaynak adı (boş = IR adı)
    bool dbgArtificial = false; // debugger'da görünmez
    SrcLoc loc;
    unsigned textLine = 0, textCol = 0; // .lir'deki yeri (hata mesajları için)
    Variable(Type *t, Function *f, std::string n) : Value(ValueKind::Variable, t), parent(f) { name = std::move(n); }
};

// ---------------------------------------------------------------- Instructions

enum class Opcode : uint8_t {
    // tamsayı
    Add, Sub, Mul, SDiv, UDiv, SRem, URem, And, Or, Xor, Shl, LShr, AShr,
    // kayan nokta
    FAdd, FSub, FMul, FDiv, FRem, FNeg,
    // decimal (inline açılır, runtime çağrısı yok)
    DAdd, DSub, DMul, DDiv, DNeg,
    // karşılaştırma (dec için ICmp signed predikatları kullanılır)
    ICmp, FCmp,
    // dönüşüm
    Trunc, ZExt, SExt, FPTrunc, FPExt, FPToSI, FPToUI, SIToFP, UIToFP,
    PtrToInt, IntToPtr, Bitcast, IntToDec, DecToInt,
    // bellek (Load/Store `ordering` ile atomic olabilir)
    Alloca, Load, Store, GEP,
    // atomic
    AtomicRMW, CmpXchg, Fence,
    // aggregate SSA
    ExtractValue, InsertValue,
    // çağrılar
    Call, CallIndirect, Intrinsic, InlineAsm, Syscall,
    // shadow stack (GC kökleri)
    GcRootStore, GcRootLoad,
    // debug
    DbgDeclare,
    // $değişkene değer kopyala: $x = copy T v
    Copy,
    // diğer
    Select,
    // terminator (hepsi en sonda olmalı: isTerminator buna bakar)
    Ret, Br, CondBr, Switch, Unreachable,
};

enum class Pred : uint8_t {
    None,
    EQ, NE, SLT, SLE, SGT, SGE, ULT, ULE, UGT, UGE,     // ICmp
    OEQ, ONE, OLT, OLE, OGT, OGE, UNO, ORD,             // FCmp
};

// C++11 bellek modeli
enum class Ordering : uint8_t { NotAtomic, Relaxed, Acquire, Release, AcqRel, SeqCst };

enum class RMWOp : uint8_t { Xchg, Add, Sub, And, Or, Xor, Max, Min, UMax, UMin };

enum class Intrin : uint8_t {
    // bellek (void)
    Memcpy, Memmove, Memset,
    // float
    Sqrt, FAbs, Floor, Ceil, Round, FTrunc, Fma, FMin, FMax,
    // tamsayı
    Abs, SMin, SMax, UMin, UMax, Ctpop, Ctlz, Cttz, Bswap,
    // taşma kontrollü: { T, i1 } döner
    SAddOv, UAddOv, SSubOv, USubOv, SMulOv, UMulOv,
    // kontrol / ipuçları
    Trap, DebugTrap, Expect, Assume, Prefetch, ReadCycleCounter,
};

enum class BranchHint : uint8_t { None, Likely, Unlikely };

const char *opcodeName(Opcode op);
const char *predName(Pred p);
const char *orderingName(Ordering o);
const char *rmwName(RMWOp o);
const char *intrinName(Intrin i);

class Instruction : public Value {
public:
    Opcode op;
    Pred pred = Pred::None;
    std::vector<Value *> ops;          // operandlar
    std::vector<BasicBlock *> blocks;  // Br/CondBr/Switch hedefleri
    Type *auxType = nullptr;           // Alloca/Load/GEP kaynak tipi, CallIndirect fonksiyon tipi, DbgDeclare değişken tipi
    Function *callee = nullptr;        // Call
    bool inBounds = true;              // GEP
    bool tail = false;                 // Call/CallIndirect: tail call ipucu
    bool isVolatile = false;           // Load/Store
    Ordering ordering = Ordering::NotAtomic; // Load/Store/AtomicRMW/CmpXchg/Fence
    RMWOp rmw = RMWOp::Add;            // AtomicRMW
    Intrin intrin = Intrin::Trap;      // Intrinsic
    BranchHint hint = BranchHint::None;// CondBr
    std::vector<unsigned> indices;     // ExtractValue/InsertValue
    unsigned slot = 0;                 // GcRootStore/GcRootLoad
    std::string asmText, asmConstraints; // InlineAsm
    bool asmSideEffect = true;
    Variable *dest = nullptr;          // sonuç bir $değişkene yazılıyorsa (o zaman %değer değildir)
    SrcLoc loc;                        // kaynak konumu (DWARF)
    unsigned textLine = 0, textCol = 0;// .lir'deki yeri (hata mesajları için)
    BasicBlock *parent = nullptr;

    Instruction(Opcode o, Type *t) : Value(ValueKind::Instruction, t), op(o) {}
    bool isTerminator() const { return op >= Opcode::Ret; }

    // Switch: ops[0] koşul, ops[1..] case değerleri; blocks[0] default, blocks[1..] case hedefleri
    void addCase(Value *v, BasicBlock *bb) { ops.push_back(v); blocks.push_back(bb); }
};

class BasicBlock {
public:
    std::string name;
    Function *parent;
    std::vector<std::unique_ptr<Instruction>> insts;

    unsigned textLine = 0, textCol = 0; // .lir'deki etiket yeri (hata mesajları için)

    BasicBlock(std::string n, Function *f) : name(std::move(n)), parent(f) {}
    Instruction *terminator() const {
        return (!insts.empty() && insts.back()->isTerminator()) ? insts.back().get() : nullptr;
    }
    std::vector<BasicBlock *> successors() const;
};

// Fonksiyon attribute'ları (bit bayrakları)
namespace FnAttr {
enum : uint32_t {
    NoInline     = 1u << 0,
    AlwaysInline = 1u << 1,
    Cold         = 1u << 2,
    Hot          = 1u << 3,
    NoReturn     = 1u << 4,
    ReadNone     = 1u << 5,  // belleğe hiç dokunmaz (saf fonksiyon)
    ReadOnly     = 1u << 6,  // sadece okur
    MinSize      = 1u << 7,
};
}

// Parametre attribute'ları: frontend'in sahiplik bilgisi (iso/frozen) burada
// noalias/readonly olarak LLVM'e geçer; vektörleştirmenin anahtarı.
struct ParamAttrs {
    bool noAlias = false;
    bool nonNull = false;
    bool readOnly = false;
    bool noCapture = false;
    uint64_t dereferenceable = 0;
    unsigned align = 0;
};

enum class CallConv : uint8_t { C, Fast };

class Function {
public:
    std::string name;
    Type *retType;
    std::vector<std::unique_ptr<Argument>> args;
    // debug (DWARF): görünen ad (boş = IR adı; IR adı linkage name olarak kalır), sahip tip,
    // self parametresi (yapay object pointer), dönüş/parametre debug tipleri (null = LightIR tipinden)
    std::string dbgName;
    DIType *dbgOwner = nullptr;
    int dbgSelf = -1;
    DIType *dbgRet = nullptr;
    std::vector<DIType *> dbgParams;
    std::vector<std::unique_ptr<BasicBlock>> blocks; // blocks[0] = entry
    std::vector<std::unique_ptr<Variable>> vars;     // $değişkenler (bildirim sırasıyla)
    Linkage linkage = Linkage::Export;
    CallConv cc = CallConv::C;
    uint32_t attrs = 0;
    std::vector<ParamAttrs> paramAttrs;
    SrcLoc loc;          // debug: tanım yeri
    unsigned textLine = 0;

    // Shadow stack: gcSlots > 0 ise fonksiyona otomatik GC çerçevesi eklenir.
    // gcCtxArg: görev bağlamı (ctx) parametresinin indeksi. ctx'in ilk alanı
    // (offset 0) zincirin tepesini tutan `ptr`dır.
    unsigned gcSlots = 0;
    int gcCtxArg = -1;

    Module *parent;

    Function(Module *m, std::string n, Type *ret, const std::vector<Type *> &params);
    Argument *arg(unsigned i) { return args[i].get(); }
    BasicBlock *addBlock(std::string name);
    Variable *addVar(Type *t, std::string name, Value *init = nullptr);
    Variable *getVar(const std::string &name) const;
    bool isDeclaration() const { return blocks.empty(); }
    Type *funcType() const;
};

// Shadow stack çerçeve düzeni (runtime/GC bu düzeni okur):
//   struct GcFrame { GcFrame *prev; i64 count; ptr roots[count]; }
//   struct TaskCtx { GcFrame *top; ... }
struct GcFrameLayout {
    void *prev;
    int64_t count;
    void *roots[];
};

class Module {
public:
    std::string name;
    TypeContext types;

    // Kaynak dosya tablosu (1 tabanlı: files[0] = #1). Boş değilse DWARF üretilir.
    std::vector<std::string> files;
    unsigned addFile(const std::string &path); // varsa mevcut indeksi döner

    explicit Module(std::string n) : name(std::move(n)) {}

    Function *addFunction(std::string name, Type *ret, const std::vector<Type *> &params,
                          Linkage l = Linkage::Export);
    Function *getFunction(const std::string &name) const;
    const std::vector<std::unique_ptr<Function>> &functions() const { return funcs_; }

    Global *addGlobal(std::string name, Type *valueType, bool isConstant = false);
    DIType *addDIType(DIType::Kind k);
    const std::vector<std::unique_ptr<DIType>> &diTypes() const { return ditypes_; }
    Global *addString(std::string name, const std::string &bytes, bool nulTerminate = false);
    const std::vector<std::unique_ptr<Global>> &globals() const { return globals_; }

    // sabitler
    ConstInt *constInt(Type *t, u128 v);
    ConstInt *constBool(bool b) { return constInt(types.i1(), b ? 1 : 0); }
    ConstFloat *constFloat(Type *t, double v);
    ConstDec *constDecRaw(i128 raw);
    ConstDec *constDec(const std::string &literal); // "123.45", "-0.5"
    ConstZero *constZero(Type *t);
    ConstZero *constNull() { return constZero(types.ptr()); }
    ConstFunc *funcAddr(Function *f);
    ConstBytes *constBytes(const std::string &bytes);
    ConstSizeOf *sizeOf(Type *t);
    ConstOffsetOf *offsetOf(Type *structTy, unsigned field);

private:
    std::vector<std::unique_ptr<Function>> funcs_;
    std::vector<std::unique_ptr<Global>> globals_;
    std::vector<std::unique_ptr<DIType>> ditypes_;
    std::vector<std::unique_ptr<Value>> consts_;
};

// ---------------------------------------------------------------- Yardımcılar

// "12.5" -> 12500000000000000000 ; geçersizse false
bool parseDecimal(const std::string &s, i128 &out);
std::string formatDecimal(i128 raw);
std::string formatI128(i128 v);

// Intrinsic sonuç tipi (taşma kontrollüler için {T, i1} struct'ı)
Type *intrinResultType(TypeContext &t, Intrin i, const std::vector<Value *> &ops);

// Metin çıktısı (.lir)
std::string print(const Module &m);

// Doğrulama; hata mesajlarını döner (boş = geçerli).
// Komut .lir'den geldiyse mesaj "satır:sütun: ..." ile başlar, değilse "@fonksiyon/blok: ...".
std::vector<std::string> verify(const Module &m);

} // namespace saqut::lir
