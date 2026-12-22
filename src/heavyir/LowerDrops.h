// drop.<Type>: releases ONLY the owned fields/elements. It does not call another drop
// (releases append to the rt_release_dead queue); the runtime frees the object's memory.
#pragma once

#include "heavyir/LowerTypes.h"
#include <deque>

namespace saqut::hir::lowering {

class ArrayAccess;
class BlockFlow;
class Counters;

// Which drop functions the module needs: declared when first asked for, defined later
class DropRegistry {
  public:
    explicit DropRegistry(const LowerContext &context)
        : out_(context.out), b_(context.builder), lt_(context.types) {}

    L::Function *drop(const Type *t);
    // Address of the type's drop function; null if there is nothing to release (the runtime only
    // frees the memory)
    L::Value *dropFnOrNull(const Type *t);
    L::Function *function(const Type *t) const { return drops_.at(t); }
    // the next type whose drop function has no body yet; nullptr: none
    const Type *nextPending();

  private:
    L::Module &out_;
    L::Builder &b_;
    L::TypeContext &lt_;
    std::unordered_map<const Type *, L::Function *> drops_;
    std::deque<const Type *> dropQueue_;
};

// The bodies of the drop functions
class DropEmitter {
  public:
    DropEmitter(const LowerContext &context, TypeLayout &layout, DropRegistry &registry,
                BlockFlow &flow, Counters &counters, ArrayAccess &arrays)
        : b_(context.builder), lt_(context.types), layout_(layout), registry_(registry),
          flow_(flow), counters_(counters), arrays_(arrays) {}

    void defineAll();

  private:
    void defineDrop(const Type *t);
    void releaseFields(const Type *t, L::Value *p);
    void releaseElements(L::Function *f, const Type *t, L::Value *p);

    L::Builder &b_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
    DropRegistry &registry_;
    BlockFlow &flow_;
    Counters &counters_;
    ArrayAccess &arrays_;
};

} // namespace saqut::hir::lowering
