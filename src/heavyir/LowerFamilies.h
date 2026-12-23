// The instruction families: each class expands the HeavyIR instructions of one kind.
#pragma once

#include "heavyir/LowerArrayAccess.h"
#include "heavyir/LowerAtomics.h"
#include "heavyir/LowerConversions.h"
#include "heavyir/LowerCounters.h"
#include "heavyir/LowerDecimal.h"
#include "heavyir/LowerDescriptors.h"

namespace saqut::hir::lowering {

// The LightIR block of every HeavyIR block of the function being lowered
using BlockMap = std::unordered_map<const Block *, L::BasicBlock *>;

class InstructionFamily {
  protected:
    explicit InstructionFamily(ValueBindings &values) : values_(values) {}
    // the LightIR value of operand k
    L::Value *op(const Instruction &I, size_t k) { return values_.val(I.ops[k]); }
    ValueBindings &values_;
};

class ArithmeticLowering : private InstructionFamily {
  public:
    ArithmeticLowering(const LowerContext &context, ValueBindings &values, TypeLayout &layout,
                       BlockFlow &flow)
        : InstructionFamily(values), b_(context.builder), out_(context.out), opts_(context.options),
          layout_(layout), flow_(flow), conversions_(context, layout, flow),
          decimal_(context, flow) {}

    void addSubMul(const Instruction &I);
    void divRem(const Instruction &I);
    void negate(const Instruction &I);
    void addWrap(const Instruction &I);
    void subWrap(const Instruction &I);
    void mulWrap(const Instruction &I);
    void bitAnd(const Instruction &I);
    void bitOr(const Instruction &I);
    void bitXor(const Instruction &I);
    void bitNot(const Instruction &I);
    void shift(const Instruction &I);
    void compare(const Instruction &I);
    void convert(const Instruction &I);
    void convertWrapping(const Instruction &I);
    void copy(const Instruction &I);
    void select(const Instruction &I);

  private:
    void checkedAddSubMul(const Instruction &I);
    L::Builder &b_;
    L::Module &out_;
    const LowerOptions &opts_;
    TypeLayout &layout_;
    BlockFlow &flow_;
    Conversions conversions_;
    DecimalLowering decimal_;
};

class ObjectLowering : private InstructionFamily {
  public:
    ObjectLowering(const LowerContext &context, ValueBindings &values, TypeLayout &layout,
                   BlockFlow &flow, DescriptorEmitter &descriptors,
                   const RuntimeDeclarations &runtime, IsolateAccess &isolate)
        : InstructionFamily(values), b_(context.builder), lt_(context.types), out_(context.out),
          layout_(layout), flow_(flow), descriptors_(descriptors), runtime_(runtime),
          isolate_(isolate) {}

    void structNew(const Instruction &I);
    void objNew(const Instruction &I);
    void fieldGet(const Instruction &I);
    void fieldSet(const Instruction &I);
    void globalLoad(const Instruction &I);
    void globalStore(const Instruction &I);
    void optNone(const Instruction &I);
    void optSome(const Instruction &I);
    void optIs(const Instruction &I);
    void optUnwrap(const Instruction &I);

  private:
    L::Value *fieldPtr(const TypeDef *d, L::Value *p, int field) {
        return b_.gep(layout_.objLayout(d), p,
                      {b_.intConst(lt_.i32(), 0), b_.intConst(lt_.i32(), field + 2)});
    }
    L::Builder &b_;
    L::TypeContext &lt_;
    L::Module &out_;
    TypeLayout &layout_;
    BlockFlow &flow_;
    DescriptorEmitter &descriptors_;
    const RuntimeDeclarations &runtime_;
    IsolateAccess &isolate_;
};

class StringLowering : private InstructionFamily {
  public:
    StringLowering(const LowerContext &context, ValueBindings &values, TypeLayout &layout,
                   BlockFlow &flow, ArrayAccess &arrays, LiteralPool &literals,
                   const RuntimeDeclarations &runtime)
        : InstructionFamily(values), b_(context.builder), lt_(context.types), layout_(layout),
          flow_(flow), arrays_(arrays), literals_(literals), runtime_(runtime) {}

    void stringLiteral(const Instruction &I);
    void stringLength(const Instruction &I);
    void bytesFind(const Instruction &I);
    void stringLetters(const Instruction &I);
    void setStringLetters(const Instruction &I);
    void stringGet(const Instruction &I);
    void stringGetUnchecked(const Instruction &I);
    void stringNew(const Instruction &I);
    void stringSetByte(const Instruction &I);
    void bytesCopy(const Instruction &I);
    void stringConcat(const Instruction &I);
    void stringEquals(const Instruction &I);

  private:
    L::Value *i32c(int v) { return b_.intConst(lt_.i32(), v); }
    L::Builder &b_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
    BlockFlow &flow_;
    ArrayAccess &arrays_;
    LiteralPool &literals_;
    const RuntimeDeclarations &runtime_;
};

class ArrayLowering : private InstructionFamily {
  public:
    ArrayLowering(const LowerContext &context, ValueBindings &values, TypeLayout &layout,
                  BlockFlow &flow, ArrayAccess &arrays, Counters &counters,
                  DescriptorEmitter &descriptors, const RuntimeDeclarations &runtime)
        : InstructionFamily(values), b_(context.builder), lt_(context.types), out_(context.out),
          hm_(context.source), layout_(layout), flow_(flow), arrays_(arrays), counters_(counters),
          descriptors_(descriptors), runtime_(runtime) {}

    void arrayNew(const Instruction &I);
    void arrayNewZero(const Instruction &I);
    void arrayNewUninit(const Instruction &I);
    void arrayLength(const Instruction &I);
    void arrayGet(const Instruction &I);
    void arrayGetUnchecked(const Instruction &I);
    void arraySet(const Instruction &I);
    void arraySetUnchecked(const Instruction &I);
    void arrayFill(const Instruction &I);
    void arraySetLength(const Instruction &I);
    void arrayReserve(const Instruction &I);
    void arrayPop(const Instruction &I);
    void arrayPush(const Instruction &I);

  private:
    L::Builder &b_;
    L::TypeContext &lt_;
    L::Module &out_;
    const Module &hm_;
    TypeLayout &layout_;
    BlockFlow &flow_;
    ArrayAccess &arrays_;
    Counters &counters_;
    DescriptorEmitter &descriptors_;
    const RuntimeDeclarations &runtime_;
};

class CounterLowering : private InstructionFamily {
  public:
    CounterLowering(const LowerContext &, ValueBindings &values, Counters &counters,
                    IsolateAccess &isolate)
        : InstructionFamily(values), counters_(counters), isolate_(isolate) {}

    void retain(const Instruction &I);
    void release(const Instruction &I);
    void init(const Instruction &I);

  private:
    Counters &counters_;
    IsolateAccess &isolate_;
};

class CallLowering : private InstructionFamily {
  public:
    CallLowering(const LowerContext &context, ValueBindings &values, TypeLayout &layout,
                 BlockFlow &flow, DescriptorEmitter &descriptors,
                 const RuntimeDeclarations &runtime, const FunctionMap &funcs)
        : InstructionFamily(values), b_(context.builder), lt_(context.types), out_(context.out),
          layout_(layout), flow_(flow), descriptors_(descriptors), runtime_(runtime), funcs_(funcs),
          atomics_(context, values, flow) {}

    void functionReference(const Instruction &I);
    void runtimeCall(const Instruction &I);
    void call(const Instruction &I);
    void boundCall(const Instruction &I);
    void tableCall(const Instruction &I);

  private:
    // the function table of the receiver's shape
    L::Value *tableFunctions(const Instruction &I, L::Value *self);
    L::Value *i32c(int v) { return b_.intConst(lt_.i32(), v); }
    L::Value *i64c(int64_t v) { return b_.intConst(lt_.i64(), v); }
    L::Builder &b_;
    L::TypeContext &lt_;
    L::Module &out_;
    TypeLayout &layout_;
    BlockFlow &flow_;
    DescriptorEmitter &descriptors_;
    const RuntimeDeclarations &runtime_;
    const FunctionMap &funcs_;
    AtomicLowering atomics_;
};

class ReferenceLowering : private InstructionFamily {
  public:
    ReferenceLowering(const LowerContext &context, ValueBindings &values, TypeLayout &layout,
                      const RuntimeDeclarations &runtime)
        : InstructionFamily(values), b_(context.builder), out_(context.out), layout_(layout),
          runtime_(runtime) {}

    void variableReference(const Instruction &I);
    void referenceLoad(const Instruction &I);
    void referenceStore(const Instruction &I);
    void bind(const Instruction &I);
    void view(const Instruction &I);
    void referenceToBits(const Instruction &I);
    void bitsToReference(const Instruction &I);
    void weakNew(const Instruction &I);
    void weakGet(const Instruction &I);

  private:
    L::Builder &b_;
    L::Module &out_;
    TypeLayout &layout_;
    const RuntimeDeclarations &runtime_;
};

class ControlLowering : private InstructionFamily {
  public:
    ControlLowering(const LowerContext &context, ValueBindings &values, BlockFlow &flow,
                    const RuntimeDeclarations &runtime, IsolateAccess &isolate,
                    const BlockMap &blocks)
        : InstructionFamily(values), b_(context.builder), lt_(context.types), flow_(flow),
          runtime_(runtime), isolate_(isolate), blocks_(blocks) {}

    void safepoint(const Instruction &I);
    void ret(const Instruction &I);
    void branch(const Instruction &I);
    void conditionalBranch(const Instruction &I);
    void unreachable(const Instruction &I);

  private:
    L::Builder &b_;
    L::TypeContext &lt_;
    BlockFlow &flow_;
    const RuntimeDeclarations &runtime_;
    IsolateAccess &isolate_;
    const BlockMap &blocks_;
};

} // namespace saqut::hir::lowering
