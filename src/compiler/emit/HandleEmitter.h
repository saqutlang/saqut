// Channels, mutexes and atomics (docs/ADR.md ADR-9/6). They are runtime objects; the typed
// methods of the std classes become runtime calls, and a value travels as a 64 bit slot: a
// reference as its bits, an integer widened, a double by its bits, and a value of more than one
// word (a decimal, an opt or Result of a number) in a box of its own. `atomic<decimal>` is the
// exception: its operations take the 128 bit value itself.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class FlowEmitter;
class OptionalEmitter;
class TypeEmitter;

class HandleEmitter {
  public:
    HandleEmitter(EmitterContext &context, ConversionEmitter &conversions,
                  CountingEmitter &counting, FlowEmitter &flow, OptionalEmitter &optionals,
                  TypeEmitter &types)
        : context_(context), builder_(context.builder), conversions_(conversions),
          counting_(counting), flow_(flow), optionals_(optionals), types_(types) {}
    bool isReferenceSlot(Ty type);
    hir::Value *toSlot(Val value); // takes over one reference of `value`
    Val fromSlot(Ty type, hir::Value *bits);
    Val emitNewHandle(Ty type, const std::vector<Val> &arguments);
    Val emitChannelMember(BuiltinMember member, const Val &channel);
    Val emitHandleCall(Intrinsic intrinsic, std::vector<Val> &arguments);

  private:
    Val receive(hir::Value *self, Ty element);
    Val decimalAtomic(Intrinsic intrinsic, hir::Value *self, std::vector<Val> &arguments);
    void atomicStep(Intrinsic intrinsic, Ty element, hir::Value *self, hir::Value *amount);

    EmitterContext &context_;
    hir::Builder &builder_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    FlowEmitter &flow_;
    OptionalEmitter &optionals_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
