// The debug type model (DWARF) of HeavyIR types; used only when debug is on.
#pragma once

#include "heavyir/LowerTypes.h"

namespace saqut::hir::lowering {

class DebugTypes {
  public:
    DebugTypes(const LowerContext &context, TypeLayout &layout)
        : out_(context.out), layout_(layout) {}

    // composite type of an obj/struct definition (visible name; class_type if the visible kind is
    // "class")
    L::DIType *diDef(const TypeDef *d);
    // HeavyIR type -> debug type of the variable/field
    L::DIType *diOf(const Type *t);

  private:
    L::DIType *diBasic(const std::string &n, unsigned bits, L::DIType::Enc e);
    L::DIType *diPtr(L::DIType *to, const std::string &name = "");
    // string: { __rc, __desc, len, bytes[] }: bytes ends with NUL; the debugger shows text
    L::DIType *diStringStruct();
    L::DIType *boundStruct(const Type *t);
    L::DIType *arrayPointer(const Type *t);

    L::Module &out_;
    TypeLayout &layout_;
    std::unordered_map<const Type *, L::DIType *> di_;
    std::unordered_map<std::string, L::DIType *> diBasic_;
    std::unordered_map<const TypeDef *, L::DIType *> diDef_;
    L::DIType *diString_ = nullptr;
};

} // namespace saqut::hir::lowering
