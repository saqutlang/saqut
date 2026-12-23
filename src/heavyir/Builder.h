// HeavyIR Builder: the single interface that builds HeavyIR through explicit function calls
// (issue #310, DECISIONS.md K-44). Both the .hir parser (Parser.cpp) and the permanent frontend use
// it; it neither produces nor reads text. The ownership rules are in docs/heavyir-ownership.md; the
// Builder does NOT check them, the final verification is in verify(). Only API misuse (no open
// function, a field type that cannot be computed) throws std::logic_error; if the same name is
// defined a second time, the defining call returns nullptr. An operand may be nullptr (a forward
// reference): the Builder never reads operands; fill them with replaceOperand before verify().
#pragma once

#include "heavyir/BuilderMutation.h"
#include "heavyir/HIR.h"

#include <memory>
#include <string>
#include <vector>

namespace saqut::hir {

// Field assignment for struct_new / obj_new: field = index into TypeDef::fields
struct FieldValue {
    int field;
    Value *value;
};

class Builder {
  public:
    explicit Builder(Module &module);
    // Closes the open function if there is one (so unplaced blocks are not left ownerless in the
    // module)
    ~Builder();
    Builder(const Builder &) = delete;
    Builder &operator=(const Builder &) = delete;

    Module &module() { return module_; }
    TypeContext &types() { return module_.types; }

    // ---- file and source location
    // Registers a source file; SrcLoc::file is this value (1-based). The same path returns the same
    // value.
    unsigned addFile(const std::string &path);
    // Attached to the instructions and $variables produced from now on; an invalid location =
    // attach nothing
    void setCurrentLocation(SrcLoc location) { currentLocation_ = location; }
    void clearCurrentLocation() { currentLocation_ = {}; }
    // Set the location of an already produced object afterwards
    void setLocation(Instruction *instruction, SrcLoc location);
    void setLocation(Var *variable, SrcLoc location);
    void setLocation(Function *function, SrcLoc location);
    void setAlwaysInline(Function *function, bool alwaysInline = true);
    // Marks parameter `index` as owned: the callee receives a +1 (the verifier checks the type)
    void setParameterOwned(Function *function, size_t index, bool owned = true);

    // ---- types
    Type *voidType() { return module_.types.voidTy(); }
    Type *boolType() { return module_.types.boolTy(); }
    Type *intType(unsigned bits, bool isSigned) { return module_.types.intTy(bits, isSigned); }
    Type *floatType(unsigned bits) { return module_.types.floatTy(bits); }
    Type *decimalType() { return module_.types.decTy(); }
    Type *stringType() { return module_.types.stringTy(); }
    Type *arrayType(Type *element) { return module_.types.arrayTy(element); }
    Type *optType(Type *inner) { return module_.types.optTy(inner); }
    // The type of the weak box of obj type `target` (the field-less obj `weak.<Name>`)
    Type *weakBoxType(Type *target) { return module_.types.weakBoxDef(target->def)->type; }
    Type *functionType(Type *returnType, std::vector<Type *> parameters) {
        return module_.types.fnTy(returnType, std::move(parameters));
    }
    Type *stackRefType(Type *target) { return module_.types.stackRefTy(target); }
    Type *anyObjectType(FnTable *table) { return module_.types.anyObjTy(table); }
    Type *boundType(Type *returnType, std::vector<Type *> parameters) {
        return module_.types.boundTy(returnType, std::move(parameters));
    }

    // Names the language reserves, such as `void`, `i64`, `opt`, `true`, cannot be type names
    static bool isReservedTypeName(const std::string &name);
    // nullptr if the name is reserved or already exists. Fields are added later with addField (for
    // self-reference).
    TypeDef *declareStruct(const std::string &name) { return declareType(name, false); }
    TypeDef *declareObject(const std::string &name) { return declareType(name, true); }
    TypeDef *findType(const std::string &name) const { return module_.types.getDef(name); }
    // Returns the field index. If the same name comes a second time the field is NOT added and -1
    // is returned (the Builder's only structural rejection, so that the field name -> index mapping
    // stays unambiguous).
    int addField(TypeDef *definition, const std::string &name, Type *type);

    // ---- layout prefixes and function tables (docs/heavyir-lowering.md "Function tables")
    // The prefix's fields must be added to `definition` first, in the same order (verify() checks).
    void setPrefix(TypeDef *definition, TypeDef *prefix) { definition->prefix = prefix; }
    void setAtomicRc(TypeDef *definition) { definition->atomicRc = true; }
    // false: it was marked already
    bool markShareable(Type *type);
    // nullptr if the name already exists
    FnTable *declareFunctionTable(const std::string &name);
    FnTable *findFunctionTable(const std::string &name) const {
        return module_.types.getTable(name);
    }
    // Returns the slot index; -1 (nothing added) if the name already exists
    int addSlot(FnTable *table, const std::string &name, Type *functionType);
    // functions[k] implements slot k (verify() checks the signatures)
    void addTableImplementation(TypeDef *definition, FnTable *table,
                                std::vector<Function *> functions) {
        definition->tables.push_back({table, std::move(functions)});
    }

    // ---- debug tags (separate from semantics; the backend carries them into DWARF without
    // understanding them)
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
    void setFunctionDefinitionLine(Function *function, unsigned line) {
        function->definitionLine = line;
    }
    void setFunctionDebugOwner(Function *function, TypeDef *owner) { function->dbgOwner = owner; }
    void setFunctionDebugSelf(Function *function, int parameterIndex) {
        function->dbgSelf = parameterIndex;
    }
    void setVariableDebugName(Var *variable, const std::string &name) { variable->dbgName = name; }
    void markVariableArtificial(Var *variable) { variable->dbgArtificial = true; }

    // ---- functions
    // nullptr if the name already exists. parameterNames may be empty; if given, it must have as
    // many entries as there are parameters.
    Function *declareFunction(const std::string &name, Type *returnType,
                              std::vector<Type *> parameters,
                              const std::vector<std::string> &parameterNames = {});
    // A function without a body (`extern`)
    Function *declareExternFunction(const std::string &name, Type *returnType,
                                    std::vector<Type *> parameters,
                                    const std::vector<std::string> &parameterNames = {});
    Function *findFunction(const std::string &name) const { return module_.getFunction(name); }

    // Starts building a body: opens the `entry` block and makes it the insertion point.
    // std::logic_error for an extern function, for a function whose body is already built, or when
    // another function is open.
    void beginFunction(Function *function);
    // Finishes. Blocks that were referenced but never placed are appended at the end (they stay
    // empty; verify() catches them).
    void endFunction();
    Function *currentFunction() const { return function_; }

    // ---- blocks
    Block *entryBlock() const;
    // Find-or-create by name. A new block is not placed (for forward references); placeBlock puts
    // it in order.
    Block *declareBlock(const std::string &name);
    // Appends the block to the end of the function's block order. false if it is already placed.
    bool placeBlock(Block *block);
    bool isPlaced(const Block *block) const;
    // declareBlock + placeBlock: nullptr if the name is already placed
    Block *appendBlock(const std::string &name);
    // Blocks that were referenced but not placed yet (in creation order)
    std::vector<Block *> unplacedBlocks() const;
    void setInsertionBlock(Block *block);
    Block *insertionBlock() const { return block_; }
    // The following instructions become $variable initial instructions (Function::initInsts); they
    // are bound with declareVariableFrom
    void setInsertionInitializers();

    // ---- $variables (declared at the start of the function; nullptr if the name already exists)
    // init: a constant, a %parameter or constString
    Var *declareVariable(Type *type, const std::string &name, Value *init);
    // init: an instruction produced under setInsertionInitializers that returns an owned (+1)
    // result
    Var *declareVariableFrom(Type *type, const std::string &name, Instruction *init);
    // `= uninit`: late initialization; the first assignment is init(), definite-assignment analysis
    // is in verify()
    Var *declareUninitializedVariable(Type *type, const std::string &name);
    Var *findVariable(const std::string &name) const;

    // ---- constants
    Value *constInt(Type *type, u128 bitPattern) { return module_.constInt(type, bitPattern); }
    Value *constSigned(Type *type, int64_t value) {
        return module_.constInt(
            type, (u128)(__int128)(builderMutation() == 12 ? (int64_t)(int32_t)value : value));
    }
    Value *constFloat(Type *type, double value) { return module_.constFloat(type, value); }
    Value *constBool(bool value) { return module_.constBool(value); }
    // `dec` constant: the value times 10^18 (support/DecimalText.h reads the text)
    Value *constDec(__int128 raw) { return module_.constDec(raw); }
    Value *constNull(Type *optionalType) { return module_.constNull(optionalType); }
    Value *constZero(Type *type) { return module_.constZero(type); }
    // "..." literal: valid only as a $variable initializer
    Value *constString(const std::string &text) { return module_.constStr(text); }

    // ---- redirecting the result
    // Writes the instruction's result to a $variable instead of a %temporary (`$x = add ...`);
    // returns the instruction
    Instruction *assignTo(Instruction *instruction, Var *variable);
    // For forward references: operands[index] = value
    void replaceOperand(Instruction *instruction, size_t index, Value *value);

    // ---- arithmetic and logic (Add..Shr; result type = type). If name is empty no %temporary name
    // is given.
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
    // Eq..Ge: the operand type is `operandType`, the result is bool
    Instruction *compare(Op op, Type *operandType, Value *left, Value *right,
                         const std::string &name = "");
    Instruction *conv(Type *from, Value *value, Type *to, const std::string &name = "");
    Instruction *convWrap(Type *from, Value *value, Type *to, const std::string &name = "");
    Instruction *copy(Type *type, Value *value, const std::string &name = "");
    Instruction *select(Type *type, Value *condition, Value *whenTrue, Value *whenFalse,
                        const std::string &name = "");

    // ---- struct / obj (fields are MOVED; the order of fields is the order in the text)
    Instruction *structNew(Type *type, const std::vector<FieldValue> &fields,
                           const std::string &name = "");
    Instruction *objNew(Type *type, const std::vector<FieldValue> &fields,
                        const std::string &name = "");
    // Result type is container->def->fields[field].type; std::logic_error if there is no definition
    // or the index overflows otherwise.
    Instruction *fieldGet(Type *container, Value *object, int field, const std::string &name = "");
    Instruction *fieldSet(Type *container, Value *object, int field, Value *value);
    // ---- module-level variables (K-72)
    // nullptr if a global of that name already exists
    GlobalVariable *declareGlobal(const std::string &name, Type *type) {
        return module_.addGlobal(name, type);
    }
    GlobalVariable *findGlobal(const std::string &name) const { return module_.getGlobal(name); }
    Instruction *globalLoad(GlobalVariable *global, const std::string &name = "");
    Instruction *globalStore(GlobalVariable *global, Value *value);

    // ---- string
    Instruction *stringConst(const std::string &text, const std::string &name = "");
    Instruction *stringLen(Value *string, const std::string &name = "");
    // The letter (code point) count cached in the string header: -1 while unknown. String literals
    // and concatenations of known strings carry it; the std `letterCount` fills the rest once.
    // The first offset >= `from` of `source` (a string or an array<u8>) that holds `byte`, -1 when there is
    // none (also for `from` outside the data). Lowers to memchr.
    Instruction *bytesFind(Value *source, Value *byte, Value *from, const std::string &name = "");
    Instruction *stringLetters(Value *string, const std::string &name = "");
    Instruction *stringSetLetters(Value *string, Value *count);
    Instruction *stringConcat(Value *left, Value *right, const std::string &name = "");
    Instruction *stringEq(Value *left, Value *right, const std::string &name = "");
    Instruction *stringGet(Value *string, Value *index, const std::string &name = "");
    // Same as stringGet without the bounds check: the caller guarantees 0 <= index < length.
    Instruction *stringGetUnchecked(Value *string, Value *index, const std::string &name = "");
    // A new owned (+1) string of `length` zero bytes (plus the zero tail). Only the code that made
    // it may fill it with stringSetUnchecked, before the string is shared: strings stay immutable.
    Instruction *stringNew(Value *length, const std::string &name = "");
    // Like stringNew without zeroing the bytes; same first-use rule as arrayNewUninit.
    Instruction *stringNewUninit(Value *length, const std::string &name = "");
    // Writes one byte; the caller guarantees 0 <= index < length of a string it just made.
    Instruction *stringSetUnchecked(Value *string, Value *index, Value *byte);
    // Copies `count` bytes from `source` (from its offset `from`) to `destination` at `destinationFrom`.
    // Each is a string or an array<u8>; no bounds check (the caller guarantees both ranges), the
    // two must not overlap, and a string destination is one that stringNew just made.
    Instruction *bytesCopy(Value *destination, Value *destinationFrom, Value *source, Value *from,
                           Value *count);

    // ---- array<element>
    Instruction *arrayNew(Type *element, Value *count, const std::string &name = "");
    Instruction *arrayNewZero(Type *element, Value *count, const std::string &name = "");
    // Elements are not zeroed; the verifier lets the result be used first by a full bytes_copy in
    // the same block (docs/heavyir-ownership.md), so no garbage is ever read.
    Instruction *arrayNewUninit(Type *element, Value *count, const std::string &name = "");
    Instruction *arrayLen(Type *element, Value *array, const std::string &name = "");
    Instruction *arrayGet(Type *element, Value *array, Value *index, const std::string &name = "");
    // Same as arrayGet without the bounds check: the caller guarantees 0 <= index < length.
    Instruction *arrayGetUnchecked(Type *element, Value *array, Value *index,
                                   const std::string &name = "");
    Instruction *arraySet(Type *element, Value *array, Value *index, Value *value);
    // Same as arraySet without the bounds check (the caller guarantees 0 <= index < length) and
    // only for elements that own nothing (numbers, bool): the old value is not released.
    Instruction *arraySetUnchecked(Type *element, Value *array, Value *index, Value *value);
    Instruction *arrayPush(Type *element, Value *array, Value *value);
    // arrayPush without the capacity check: the caller made room first with arrayReserve (writing past
    // the capacity corrupts memory). The value is moved in like arrayPush.
    // Fill protocol (docs/heavyir-ownership.md "array_fill"): after arrayReserve, arrayFill writes the
    // slots beyond the length (the value is moved in, no old value is released, no bound is checked) and
    // one arraySetLen then counts them. Until then the array still looks as long as it was.
    Instruction *arrayFill(Type *element, Value *array, Value *index, Value *value);
    Instruction *arraySetLen(Type *element, Value *array, Value *length);
    Instruction *arrayPushReserved(Type *element, Value *array, Value *value);
    // Releases the last element and shortens the array; panics (bounds) when it is empty.
    Instruction *arrayPop(Type *element, Value *array);
    // Makes room for `capacity` elements; the length does not change (the data block may move).
    Instruction *arrayReserve(Type *element, Value *array, Value *capacity);

    // ---- opt<inner>
    Instruction *optNone(Type *inner, const std::string &name = "");
    Instruction *optSome(Type *inner, Value *value, const std::string &name = "");
    Instruction *optIs(Type *inner, Value *optional, const std::string &name = "");
    Instruction *optUnwrap(Type *inner, Value *optional, const std::string &name = "");

    // ---- RC (always an explicit instruction)
    // `stamp` (optional, an i64 $variable; K-109 "temporary borrow rule"): a retain writes the collector's epoch
    // into it, the matching release does not register a cycle candidate while the epoch is unchanged.
    // call_runtime: a call of a registered runtime symbol (verified against runtimeSignature)
    Instruction *callRuntime(Type *returnType, const std::string &symbol, const std::vector<Value *> &arguments,
                             const std::string &name = "");
    Instruction *retain(Type *type, Value *value, Value *stamp = nullptr);
    Instruction *release(Type *type, Value *value, Value *stamp = nullptr);
    // init T $x, v: the first assignment of an uninit $variable (v is moved). `variable` must be a
    // $variable; if not (a faulty program coming from text) the Builder does not reject it,
    // verify() catches it.
    Instruction *init(Type *type, Value *variable, Value *value);

    // ---- function calls
    Instruction *functionReference(Function *callee, const std::string &name = "");
    // With the written function type (verify() catches a mismatch with callee->fnType())
    Instruction *functionReference(Type *writtenType, Function *callee,
                                   const std::string &name = "");
    Instruction *call(Function *callee, const std::vector<Value *> &arguments,
                      const std::string &name = "");
    Instruction *call(Type *returnType, Function *callee, const std::vector<Value *> &arguments,
                      const std::string &name = "");
    Instruction *callIndirect(Type *returnType, Value *function,
                              const std::vector<Value *> &arguments, const std::string &name = "");

    // ---- stack references (docs/heavyir-lowering.md "Stack references")
    // var_ref T $x -> stackref<T>: the address of a $variable (the operand must be a $variable)
    Instruction *varRef(Type *type, Value *variable, const std::string &name = "");
    // ref_load T %r -> T (borrowed, like field_get); ref_store T %r, v (v is moved, the old value
    // is not released)
    Instruction *refLoad(Type *type, Value *reference, const std::string &name = "");
    Instruction *refStore(Type *type, Value *reference, Value *value);
    // bind fn(stackref<E>, P...) -> R %f, %env -> bound(P...) -> R: env is kept in a frame slot,
    // the result carries the function and the slot's address. std::logic_error if functionType has
    // no environment parameter.
    Instruction *bind(Type *functionType, Value *function, Value *environment,
                      const std::string &name = "");
    // call_bound R %b(args): calls the bound function with its environment first
    Instruction *callBound(Type *returnType, Value *bound, const std::vector<Value *> &arguments,
                           const std::string &name = "");

    // ---- layout prefixes and function tables
    // obj_view T %x: the same reference seen as T (x's type or one of its prefixes), borrowed
    Instruction *objView(Type *target, Value *object, const std::string &name = "");
    // weak_new T %x -> the weak box of x (owned, +1); weak_get T %w -> opt<T> (owned, +1; null when T died)
    Instruction *weakNew(Type *target, Value *object, const std::string &name = "");
    Instruction *weakGet(Type *target, Value *box, const std::string &name = "");
    // ref_bits T %x -> i64: the pointer of a ref (obj, string, array, anyobj) as a number; no count changes.
    // bits_ref T %b -> T: a ref from such a number (borrowed: the one who made the number owns the count).
    Instruction *refBits(Type *type, Value *reference, const std::string &name = "");
    Instruction *bitsRef(Type *type, Value *bits, const std::string &name = "");
    // anyobj_from Table %x -> anyobj<Table>: the same reference, borrowed
    Instruction *anyObjectFrom(FnTable *table, Value *object, const std::string &name = "");
    // call_table R Table.slot %x(args): the function in slot `slot` of x's own table, x first.
    // std::logic_error if the slot index is out of range.
    Instruction *callTable(Type *returnType, FnTable *table, int slot, Value *receiver,
                           const std::vector<Value *> &arguments, const std::string &name = "");

    // ---- terminator'lar
    Instruction *ret(Value *value);
    Instruction *retVoid();
    Instruction *br(Block *target);
    Instruction *condBr(Value *condition, Block *whenTrue, Block *whenFalse);
    Instruction *safepoint(); // preemption poll (verifier: entry block start or before a back edge)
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
    // Produces the instruction and places it at the insertion point (end of a block or the initial
    // instructions)
    Instruction *emit(Op op, Type *type, Type *aux, std::vector<Value *> operands,
                      const std::string &name = "");
    Instruction *emitNew(Op op, Type *type, const std::vector<FieldValue> &fields,
                         const std::string &name);
    Instruction *emitCall(Op op, Type *returnType, Function *callee, std::vector<Value *> operands,
                          const std::string &name);
};

} // namespace saqut::hir
