// HeavyIR Builder: HeavyIR'ı açık fonksiyon çağrılarıyla kuran tek arayüz (issue #310, HANDOFF
// #44). Hem .hir ayrıştırıcısı (Parser.cpp) hem kalıcı frontend bunu kullanır; metin üretmez, metin
// okumaz. Sahiplik kuralları docs/heavyir-ownership.md'dedir; Builder onları DENETLEMEZ, son
// doğrulama verify()'dadır. Yalnız API yanlış kullanımı (açık fonksiyon yok, alan tipi
// hesaplanamıyor) std::logic_error fırlatır; aynı ad ikinci kez tanımlanırsa tanımlayan çağrı
// nullptr döner. Operand olarak nullptr verilebilir (ileri başvuru): Builder operandı okumaz;
// verify()'dan önce replaceOperand ile doldurulmalıdır.
#pragma once

#include "heavyir/BuilderMutation.h"
#include "heavyir/HIR.h"

#include <memory>
#include <string>
#include <vector>

namespace saqut::hir {

// struct_new / obj_new için alan ataması: field = TypeDef::fields indeksi
struct FieldValue {
    int field;
    Value *value;
};

class Builder {
  public:
    explicit Builder(Module &module);
    // Açık kalmış fonksiyon varsa kapatır (yerleştirilmemiş bloklar modülde sahipsiz kalmasın)
    ~Builder();
    Builder(const Builder &) = delete;
    Builder &operator=(const Builder &) = delete;

    Module &module() { return module_; }
    TypeContext &types() { return module_.types; }

    // ---- dosya ve kaynak konumu
    // Kaynak dosyayı kaydeder; SrcLoc::file bu değerdir (1 tabanlı). Aynı yol aynı değeri döner.
    unsigned addFile(const std::string &path);
    // Bundan sonra üretilen komut ve $değişkenlere iliştirilir; geçersiz konum = iliştirme
    void setCurrentLocation(SrcLoc location) { currentLocation_ = location; }
    void clearCurrentLocation() { currentLocation_ = {}; }
    // Üretilmiş bir nesnenin konumunu sonradan ayarla
    void setLocation(Instruction *instruction, SrcLoc location);
    void setLocation(Var *variable, SrcLoc location);
    void setLocation(Function *function, SrcLoc location);

    // ---- tipler
    Type *voidType() { return module_.types.voidTy(); }
    Type *boolType() { return module_.types.boolTy(); }
    Type *intType(unsigned bits, bool isSigned) { return module_.types.intTy(bits, isSigned); }
    Type *floatType(unsigned bits) { return module_.types.floatTy(bits); }
    Type *stringType() { return module_.types.stringTy(); }
    Type *arrayType(Type *element) { return module_.types.arrayTy(element); }
    Type *optType(Type *inner) { return module_.types.optTy(inner); }
    Type *functionType(Type *returnType, std::vector<Type *> parameters) {
        return module_.types.fnTy(returnType, std::move(parameters));
    }

    // `void`, `i64`, `opt`, `true` gibi dilin ayırdığı adlar tip adı olamaz
    static bool isReservedTypeName(const std::string &name);
    // Ad ayrılmışsa veya zaten varsa nullptr. Alanlar sonra addField ile eklenir (öz-referans
    // için).
    TypeDef *declareStruct(const std::string &name) { return declareType(name, false); }
    TypeDef *declareObject(const std::string &name) { return declareType(name, true); }
    TypeDef *findType(const std::string &name) const { return module_.types.getDef(name); }
    // Alan indeksini döner. Aynı ad ikinci kez gelirse alan EKLENMEZ ve -1 döner (alan adı → indeks
    // eşlemesi belirsiz kalmasın diye Builder'ın tek yapısal reddi).
    int addField(TypeDef *definition, const std::string &name, Type *type);

    // ---- debug etiketleri (semantikten ayrı; backend anlamadan DWARF'a taşır)
    void setTypeDebugName(TypeDef *definition, const std::string &name) {
        definition->dbgName = name;
    }
    void setTypeDebugKind(TypeDef *definition, const std::string &kind) {
        definition->dbgKind = kind;
    }
    void setFieldDebugName(TypeDef *definition, int field, const std::string &name);
    void setFunctionDebugName(Function *function, const std::string &name) {
        function->dbgName = name;
    }
    void setFunctionDebugKind(Function *function, const std::string &kind) {
        function->dbgKind = kind;
    }
    void setFunctionDebugOwner(Function *function, TypeDef *owner) { function->dbgOwner = owner; }
    void setFunctionDebugSelf(Function *function, int parameterIndex) {
        function->dbgSelf = parameterIndex;
    }
    void setVariableDebugName(Var *variable, const std::string &name) { variable->dbgName = name; }
    void markVariableArtificial(Var *variable) { variable->dbgArtificial = true; }

    // ---- fonksiyonlar
    // Ad zaten varsa nullptr. parameterNames boş olabilir; verilirse parametre sayısı kadar
    // olmalıdır.
    Function *declareFunction(const std::string &name, Type *returnType,
                              std::vector<Type *> parameters,
                              const std::vector<std::string> &parameterNames = {});
    // Gövdesiz (`extern`) fonksiyon
    Function *declareExternFunction(const std::string &name, Type *returnType,
                                    std::vector<Type *> parameters,
                                    const std::vector<std::string> &parameterNames = {});
    Function *findFunction(const std::string &name) const { return module_.getFunction(name); }

    // Gövde kurmayı başlatır: `entry` bloğunu açar ve ekleme noktası yapar. Extern fonksiyon veya
    // gövdesi zaten kurulmuş fonksiyon için, ya da başka fonksiyon açıkken std::logic_error.
    void beginFunction(Function *function);
    // Bitirir. Başvurulup yerleştirilmemiş bloklar sona eklenir (boş kalır, verify() yakalar).
    void endFunction();
    Function *currentFunction() const { return function_; }

    // ---- bloklar
    Block *entryBlock() const;
    // Ada göre bul-ya-da-yarat. Yeni blok yerleştirilmemiştir (ileri başvuru için); placeBlock ile
    // sıraya girer.
    Block *declareBlock(const std::string &name);
    // Bloğu fonksiyonun blok sırasının sonuna ekler. Zaten yerleştirilmişse false.
    bool placeBlock(Block *block);
    bool isPlaced(const Block *block) const;
    // declareBlock + placeBlock: ad zaten yerleştirilmişse nullptr
    Block *appendBlock(const std::string &name);
    // Başvurulmuş ama henüz yerleştirilmemiş bloklar (oluşturulma sırasıyla)
    std::vector<Block *> unplacedBlocks() const;
    void setInsertionBlock(Block *block);
    Block *insertionBlock() const { return block_; }
    // Sonraki komutlar $değişken başlangıç komutu olur (Function::initInsts); declareVariableFrom
    // ile bağlanır
    void setInsertionInitializers();

    // ---- $değişkenler (fonksiyon başında bildirilir; ad zaten varsa nullptr)
    // init: sabit, %parametre veya constString
    Var *declareVariable(Type *type, const std::string &name, Value *init);
    // init: setInsertionInitializers sırasında üretilmiş, +1 sahipli sonuç dönen komut
    Var *declareVariableFrom(Type *type, const std::string &name, Instruction *init);
    // `= uninit`: geç başlatma; ilk atama init() ile, kesin atama analizi verify()'da
    Var *declareUninitializedVariable(Type *type, const std::string &name);
    Var *findVariable(const std::string &name) const;

    // ---- sabitler
    Value *constInt(Type *type, u128 bitPattern) { return module_.constInt(type, bitPattern); }
    Value *constSigned(Type *type, int64_t value) {
        return module_.constInt(
            type, (u128)(__int128)(builderMutation() == 12 ? (int64_t)(int32_t)value : value));
    }
    Value *constFloat(Type *type, double value) { return module_.constFloat(type, value); }
    Value *constBool(bool value) { return module_.constBool(value); }
    Value *constNull(Type *optionalType) { return module_.constNull(optionalType); }
    Value *constZero(Type *type) { return module_.constZero(type); }
    // "..." literal'i: yalnız $değişken başlangıcında geçerli
    Value *constString(const std::string &text) { return module_.constStr(text); }

    // ---- sonucu yönlendirme
    // Komutun sonucunu %geçici yerine $değişkene yazar (`$x = add ...`); komutu döner
    Instruction *assignTo(Instruction *instruction, Var *variable);
    // İleri başvurular için: operands[index] = value
    void replaceOperand(Instruction *instruction, size_t index, Value *value);

    // ---- aritmetik ve mantık (Add..Shr; sonuç tipi = type). name boşsa %geçici adı verilmez.
    Instruction *binary(Op op, Type *type, Value *left, Value *right, const std::string &name = "");
    Instruction *add(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Add, t, a, b, n);
    }
    Instruction *sub(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Sub, t, a, b, n);
    }
    Instruction *mul(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Mul, t, a, b, n);
    }
    Instruction *div(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Div, t, a, b, n);
    }
    Instruction *rem(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Rem, t, a, b, n);
    }
    Instruction *addWrap(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::AddWrap, t, a, b, n);
    }
    Instruction *subWrap(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::SubWrap, t, a, b, n);
    }
    Instruction *mulWrap(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::MulWrap, t, a, b, n);
    }
    Instruction *bitAnd(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::And, t, a, b, n);
    }
    Instruction *bitOr(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Or, t, a, b, n);
    }
    Instruction *bitXor(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Xor, t, a, b, n);
    }
    Instruction *shiftLeft(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Shl, t, a, b, n);
    }
    Instruction *shiftRight(Type *t, Value *a, Value *b, const std::string &n = "") {
        return binary(Op::Shr, t, a, b, n);
    }
    // Neg ve Not
    Instruction *unary(Op op, Type *type, Value *operand, const std::string &name = "");
    Instruction *negate(Type *t, Value *a, const std::string &n = "") {
        return unary(Op::Neg, t, a, n);
    }
    Instruction *bitNot(Type *t, Value *a, const std::string &n = "") {
        return unary(Op::Not, t, a, n);
    }
    // Eq..Ge: operand tipi `operandType`, sonuç bool
    Instruction *compare(Op op, Type *operandType, Value *left, Value *right,
                         const std::string &name = "");
    Instruction *conv(Type *from, Value *value, Type *to, const std::string &name = "");
    Instruction *copy(Type *type, Value *value, const std::string &name = "");
    Instruction *select(Type *type, Value *condition, Value *whenTrue, Value *whenFalse,
                        const std::string &name = "");

    // ---- struct / obj (alanlar TAŞINIR; fields sırası metindeki sıradır)
    Instruction *structNew(Type *type, const std::vector<FieldValue> &fields,
                           const std::string &name = "");
    Instruction *objNew(Type *type, const std::vector<FieldValue> &fields,
                        const std::string &name = "");
    // Sonuç tipi container->def->fields[field].type; tanım yoksa veya indeks taşıyorsa
    // std::logic_error
    Instruction *fieldGet(Type *container, Value *object, int field, const std::string &name = "");
    Instruction *fieldSet(Type *container, Value *object, int field, Value *value);

    // ---- string
    Instruction *stringConst(const std::string &text, const std::string &name = "");
    Instruction *stringLen(Value *string, const std::string &name = "");
    Instruction *stringConcat(Value *left, Value *right, const std::string &name = "");
    Instruction *stringEq(Value *left, Value *right, const std::string &name = "");
    Instruction *stringGet(Value *string, Value *index, const std::string &name = "");

    // ---- array<element>
    Instruction *arrayNew(Type *element, Value *count, const std::string &name = "");
    Instruction *arrayNewZero(Type *element, Value *count, const std::string &name = "");
    Instruction *arrayLen(Type *element, Value *array, const std::string &name = "");
    Instruction *arrayGet(Type *element, Value *array, Value *index, const std::string &name = "");
    Instruction *arraySet(Type *element, Value *array, Value *index, Value *value);
    Instruction *arrayPush(Type *element, Value *array, Value *value);

    // ---- opt<inner>
    Instruction *optNone(Type *inner, const std::string &name = "");
    Instruction *optSome(Type *inner, Value *value, const std::string &name = "");
    Instruction *optIs(Type *inner, Value *optional, const std::string &name = "");
    Instruction *optUnwrap(Type *inner, Value *optional, const std::string &name = "");

    // ---- RC (her zaman açık komut)
    Instruction *retain(Type *type, Value *value);
    Instruction *release(Type *type, Value *value);
    // init T $x, v: uninit $değişkenin ilk ataması (v taşınır). `variable` bir $değişken olmalıdır;
    // değilse (metinden gelen hatalı program) Builder reddetmez, verify() yakalar.
    Instruction *init(Type *type, Value *variable, Value *value);

    // ---- fonksiyon çağrıları
    Instruction *functionReference(Function *callee, const std::string &name = "");
    // Yazılı fonksiyon tipiyle (callee->fnType() ile uyuşmazsa verify() yakalar)
    Instruction *functionReference(Type *writtenType, Function *callee,
                                   const std::string &name = "");
    Instruction *call(Function *callee, const std::vector<Value *> &arguments,
                      const std::string &name = "");
    Instruction *call(Type *returnType, Function *callee, const std::vector<Value *> &arguments,
                      const std::string &name = "");
    Instruction *callIndirect(Type *returnType, Value *function,
                              const std::vector<Value *> &arguments, const std::string &name = "");

    // ---- terminator'lar
    Instruction *ret(Value *value);
    Instruction *retVoid();
    Instruction *br(Block *target);
    Instruction *condBr(Value *condition, Block *whenTrue, Block *whenFalse);
    Instruction *unreachable();

  private:
    Module &module_;
    Function *function_ = nullptr;
    Block *block_ = nullptr;
    bool insertInitializers_ = false;
    SrcLoc currentLocation_;
    std::vector<std::unique_ptr<Block>> pendingBlocks_;

    TypeDef *declareType(const std::string &name, bool isObject);
    Function *declareFunctionImpl(const std::string &name, Type *returnType,
                                  std::vector<Type *> parameters,
                                  const std::vector<std::string> &parameterNames, bool isExtern);
    void requireOpenFunction(const char *what) const;
    // Komutu üretir ve ekleme noktasına (blok sonu veya başlangıç komutları) yerleştirir
    Instruction *emit(Op op, Type *type, Type *aux, std::vector<Value *> operands,
                      const std::string &name = "");
    Instruction *emitNew(Op op, Type *type, const std::vector<FieldValue> &fields,
                         const std::string &name);
    Instruction *emitCall(Op op, Type *returnType, Function *callee, std::vector<Value *> operands,
                          const std::string &name);
};

} // namespace saqut::hir
