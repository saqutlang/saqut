// HeavyIR — saqut'un yüksek seviyeli IR'ı. Metin uzantısı: .hir
//
//   Frontend (OOP, sugar) -> HeavyIR -> LightIR -> LLVM
//
// Felsefe: dil Java/C++ kadar katı. Bellek, hız ve güvenlikten taviz yok;
// örtük hiçbir şey yok, her maliyet IR'da görünür.
//
// Temel model (LightIR ile aynı):
//  - CFG: isimli bloklar, açık terminator'lar. SSA yok, phi yok.
//  - $değişken: fonksiyon başında tipiyle ve ZORUNLU başlangıç değeriyle bildirilir;
//    ya da `= uninit` (sadece referans tipleri/referans alanlı struct) + `init T $x, v` ile geç başlatılır.
//  - %geçici: sadece kendi bloğunda; %param: değişmez, her blokta.
//  - Tipler her komutta açıkça yazılır; parser çıkarım yapmaz, hataları verifier bulur.
//
// Sahiplik (RC) sözleşmesi — retain/release her zaman açık komuttur:
//  - obj_new, array_new, string_concat ve çağrı dönüş değerleri SAHİPLİ (+1) döner.
//  - Fonksiyon parametreleri ÖDÜNÇ alınır (çağıran sahipliği korur).
//  - field_get, array_get, opt_unwrap ÖDÜNÇ referans verir (retain yok).
//  - obj_new/struct_new alanları, field_set, array_set, array_push, opt_some değeri
//    TAŞIR (move): sayaç değişmez, sahiplik hedefe geçer. Eski değeri bırakmak
//    (field_set/array_set öncesi) frontend'in işidir.
//  - copy hiçbir zaman retain etmez; struct kopyası gerekiyorsa `retain Struct %s`.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace saqut::hir {

using u128 = unsigned __int128;

// ---------------------------------------------------------------- Kaynak konumu

struct SrcLoc {
    unsigned file = 0, line = 0, col = 0; // file: Module::files'a 1 tabanlı indeks
    bool valid() const { return file && line; }
};

// ---------------------------------------------------------------- Tipler

enum class TypeKind : uint8_t { Void, Bool, Int, Float, Struct, Obj, String, Array, Opt, Fn };
inline constexpr unsigned TYPE_KIND_COUNT = (unsigned)TypeKind::Fn + 1;
// Metindeki adı (docs/heavyir-debug.md tablosu bu adlarla eşleşir): void, bool, int, float, struct, obj, string, array, opt, fn
const char *typeKindName(TypeKind k);

struct TypeDef; // struct / obj tanımı

class Type {
public:
    TypeKind kind;
    unsigned bits = 0;       // Int/Float
    bool isSigned = false;   // Int
    TypeDef *def = nullptr;  // Struct/Obj
    Type *elem = nullptr;    // Array/Opt eleman tipi, Fn dönüş tipi
    std::vector<Type *> params; // Fn

    explicit Type(TypeKind k) : kind(k) {}
    bool isVoid() const { return kind == TypeKind::Void; }
    bool isBool() const { return kind == TypeKind::Bool; }
    bool isInt() const { return kind == TypeKind::Int; }
    bool isFloat() const { return kind == TypeKind::Float; }
    bool isStruct() const { return kind == TypeKind::Struct; }
    bool isObj() const { return kind == TypeKind::Obj; }
    bool isString() const { return kind == TypeKind::String; }
    bool isArray() const { return kind == TypeKind::Array; }
    bool isOpt() const { return kind == TypeKind::Opt; }
    bool isFn() const { return kind == TypeKind::Fn; }
    // Heap'te yaşayan, RC'li, asla null olmayan referans
    bool isRef() const { return isObj() || isString() || isArray(); }
    bool isNumeric() const { return isInt() || isFloat(); }
    // retain/release'in bir şey yaptığı tipler (ref, opt<ref>, ref içeren struct)
    bool hasRefs() const;
    // Değerin "sıfır" olabildiği tipler: içinde non-null referans yok
    bool zeroable() const;
    std::string str() const;
};

// ---------------------------------------------------------------- Debug etiketleri
// Semantikten tamamen ayrıdır: backend bunları ANLAMADAN DWARF'a taşır. Tüm etiketler
// silindiğinde programın çıktısı ve davranışı birebir aynı kalır (testte doğrulanır).
// Metinde ayrı satırlardır:  debug type|field|func|var ...

struct Field {
    std::string name;
    Type *type;
    std::string dbgName; // görünen ad (boş = IR adı)
};

struct TypeDef {
    std::string name;
    bool isObj;              // true: obj (referans), false: struct (değer)
    std::vector<Field> fields;
    Type *type = nullptr;    // bu tanımın tipi
    unsigned textLine = 0, textCol = 0;
    // debug: görünen ad ve görünen tür (serbest metin: "class", "interface", ... backend anlamaz)
    std::string dbgName, dbgKind;
    bool hasDebug() const {
        if (!dbgName.empty() || !dbgKind.empty()) return true;
        for (auto &f : fields)
            if (!f.dbgName.empty()) return true;
        return false;
    }
    int fieldIndex(const std::string &n) const {
        for (size_t i = 0; i < fields.size(); ++i)
            if (fields[i].name == n) return (int)i;
        return -1;
    }
};

class TypeContext {
public:
    TypeContext();
    Type *voidTy() { return void_; }
    Type *boolTy() { return bool_; }
    Type *intTy(unsigned bits, bool isSigned);
    Type *i64() { return intTy(64, true); }
    Type *i32() { return intTy(32, true); }
    Type *floatTy(unsigned bits) { return bits == 32 ? f32_ : f64_; }
    Type *stringTy() { return string_; }
    Type *arrayTy(Type *elem);
    Type *optTy(Type *inner);
    Type *fnTy(Type *ret, std::vector<Type *> params);
    TypeDef *addDef(std::string name, bool isObj);
    TypeDef *getDef(const std::string &name) const;
    const std::vector<std::unique_ptr<TypeDef>> &defs() const { return defs_; }

private:
    std::vector<std::unique_ptr<Type>> owned_;
    std::vector<std::unique_ptr<TypeDef>> defs_;
    Type *void_, *bool_, *f32_, *f64_, *string_;
    Type *make(TypeKind k);
};

// ---------------------------------------------------------------- Değerler

enum class ValueKind : uint8_t {
    ConstInt, ConstFloat, ConstBool, ConstNull, ConstZero, ConstStr, // sabitler
    Param, Var, Inst,
};

class Function;
class Block;
class Instruction;

class Value {
public:
    const ValueKind vkind;
    Type *type;
    std::string name;
    Value(ValueKind k, Type *t) : vkind(k), type(t) {}
    virtual ~Value() = default;
    bool isConstant() const { return vkind <= ValueKind::ConstStr; }
};

class ConstInt : public Value {
public:
    u128 value; // bit deseni
    ConstInt(Type *t, u128 v) : Value(ValueKind::ConstInt, t), value(v) {}
};
class ConstFloat : public Value {
public:
    double value;
    ConstFloat(Type *t, double v) : Value(ValueKind::ConstFloat, t), value(v) {}
};
class ConstBool : public Value {
public:
    bool value;
    ConstBool(Type *t, bool v) : Value(ValueKind::ConstBool, t), value(v) {}
};
// `null`: sadece opt<T> tipinde geçerlidir (verifier denetler)
class ConstNull : public Value {
public:
    explicit ConstNull(Type *t) : Value(ValueKind::ConstNull, t) {}
};
// `zeroinit`: sadece zeroable() tiplerde geçerlidir
class ConstZero : public Value {
public:
    explicit ConstZero(Type *t) : Value(ValueKind::ConstZero, t) {}
};
// "..." string literal'i: sadece $değişken başlangıcında; statik ve ölümsüz
class ConstStr : public Value {
public:
    std::string text;
    ConstStr(Type *t, std::string s) : Value(ValueKind::ConstStr, t), text(std::move(s)) {}
};

class Param : public Value {
public:
    Function *parent;
    unsigned index;
    Param(Type *t, Function *f, unsigned i) : Value(ValueKind::Param, t), parent(f), index(i) {}
};

class Var : public Value {
public:
    Function *parent;
    // Başlangıç değeri zorunlu; ikisinden biri:
    //  - init: sabit, %param veya string literal
    //  - initInst: +1 sahipli sonuç dönen komut (obj_new, array_new, struct_new, string_concat, call);
    //    fonksiyon girişinde, bildirim sırasıyla çalışır. Sahibi Function::initInsts.
    Value *init = nullptr;
    Instruction *initInst = nullptr;
    // debug: kaynak adı (IR adından farklıysa) ve yapay bayrağı (frontend geçicisi: debugger'da görünmez)
    std::string dbgName;
    bool dbgArtificial = false;
    // `var T $x = uninit`: başlangıç değeri yok; ilk atama `init` ile. Kesin atama analizi (verifier) denetler.
    bool uninit = false;
    SrcLoc loc;
    unsigned textLine = 0, textCol = 0;
    Var(Type *t, Function *f, std::string n) : Value(ValueKind::Var, t), parent(f) { name = std::move(n); }
};

// ---------------------------------------------------------------- Komutlar

enum class Op : uint8_t {
    // aritmetik (tamsayıda taşma -> panic; float'ta IEEE)
    Add, Sub, Mul, Div, Rem, Neg,
    AddWrap, SubWrap, MulWrap,      // açıkça taşmalı
    And, Or, Xor, Not, Shl, Shr,    // Shl/Shr: kaydırma >= bit genişliği -> panic
    // karşılaştırma (sonuç bool; işaretlilik tipten gelir)
    Eq, Ne, Lt, Le, Gt, Ge,
    // dönüşüm (daraltan/işaret değiştiren her durumda kontrollü)
    Conv,
    // değer
    Copy, Select,
    // struct / obj
    StructNew, ObjNew, FieldGet, FieldSet,
    // string
    StringConst, StringLen, StringConcat, StringEq, StringGet,
    // array
    ArrayNew, ArrayNewZero, ArrayLen, ArrayGet, ArraySet, ArrayPush,
    // opt
    OptNone, OptSome, OptIs, OptUnwrap,
    // RC
    Retain, Release,
    Init, // init T $x, v: uninit $değişkenin ilk ataması (v taşınır, eski değer yok)
    // fonksiyon
    FnRef, Call, CallIndirect,
    // terminator (sonda kalmalı)
    Ret, Br, CondBr, Unreachable,
};

// Komut sayısı: terminator'lar sonda, Unreachable sonuncu kalmalı (yeni komutlar terminator'lardan önce eklenir)
inline constexpr unsigned OP_COUNT = (unsigned)Op::Unreachable + 1;
const char *opName(Op op);

class Instruction : public Value {
public:
    Op op;
    std::vector<Value *> ops;
    std::vector<Block *> blocks;     // Br/CondBr
    Type *aux = nullptr;             // komutun yazılı tipi (container/eleman/kaynak)
    int field = -1;                  // FieldGet/FieldSet alan indeksi
    std::vector<int> fieldOrder;     // StructNew/ObjNew: ops[i] hangi alana (metindeki sıra)
    std::string str;                 // StringConst metni
    Function *callee = nullptr;      // Call / FnRef
    Var *dest = nullptr;             // sonuç $değişkene yazılıyorsa
    SrcLoc loc;
    unsigned textLine = 0, textCol = 0;
    Block *parent = nullptr;

    Instruction(Op o, Type *t) : Value(ValueKind::Inst, t), op(o) {}
    bool isTerminator() const { return op >= Op::Ret; }
};

class Block {
public:
    std::string name;
    Function *parent;
    std::vector<std::unique_ptr<Instruction>> insts;
    unsigned textLine = 0, textCol = 0;
    Block(std::string n, Function *f) : name(std::move(n)), parent(f) {}
    Instruction *terminator() const {
        return (!insts.empty() && insts.back()->isTerminator()) ? insts.back().get() : nullptr;
    }
};

class Module;

class Function {
public:
    std::string name;
    Type *retType;
    std::vector<std::unique_ptr<Param>> params;
    std::vector<std::unique_ptr<Var>> vars;
    std::vector<std::unique_ptr<Instruction>> initInsts; // $değişken başlangıç komutları
    std::vector<std::unique_ptr<Block>> blocks; // blocks[0] = entry
    bool isExtern = false;
    SrcLoc loc;
    unsigned textLine = 0;
    Module *parent;
    // debug: görünen ad ("Panel.rect"), sahip tip, tür (serbest metin: "method", "static", "free"...),
    // self parametresinin indeksi (-1 = yok). IR adı (linkage name) ayrı kalır.
    std::string dbgName, dbgKind;
    TypeDef *dbgOwner = nullptr;
    int dbgSelf = -1;
    bool hasDebug() const {
        if (!dbgName.empty() || !dbgKind.empty() || dbgOwner || dbgSelf >= 0) return true;
        for (auto &v : vars)
            if (!v->dbgName.empty() || v->dbgArtificial) return true;
        return false;
    }

    Function(Module *m, std::string n, Type *ret, const std::vector<Type *> &ps);
    Var *addVar(Type *t, std::string n, Value *init);
    Var *getVar(const std::string &n) const;
    Block *addBlock(std::string n);
    Type *fnType();
};

class Module {
public:
    std::string name;
    TypeContext types;
    std::vector<std::string> files; // 1 tabanlı: files[0] = #1

    explicit Module(std::string n) : name(std::move(n)) {}
    unsigned addFile(const std::string &path);
    Function *addFunction(std::string n, Type *ret, const std::vector<Type *> &ps);
    Function *getFunction(const std::string &n) const;
    const std::vector<std::unique_ptr<Function>> &functions() const { return funcs_; }

    ConstInt *constInt(Type *t, u128 v);
    ConstFloat *constFloat(Type *t, double v);
    ConstBool *constBool(bool v);
    ConstNull *constNull(Type *optT);
    ConstZero *constZero(Type *t);
    ConstStr *constStr(const std::string &s);

private:
    std::vector<std::unique_ptr<Function>> funcs_;
    std::vector<std::unique_ptr<Value>> consts_;
};

// Tüm debug etiketlerini sil (kritik test: davranış değişmemeli)
void stripDebug(Module &m);

// .hir metni
std::string print(const Module &m);
// Doğrulama: "satır:sütun: mesaj" (metinden geldiyse) veya "@fonksiyon/blok: mesaj"
std::vector<std::string> verify(const Module &m);

} // namespace saqut::hir
