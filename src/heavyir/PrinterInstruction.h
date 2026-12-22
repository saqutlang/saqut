// One instruction in .hir text.
#pragma once

#include "heavyir/PrinterNames.h"

namespace saqut::hir::printing {

class InstructionPrinter {
  public:
    InstructionPrinter(std::string &out, ValueNames &names) : o_(out), names_(names) {}

    // withResult: the "%x = " part and the location
    void print(const Instruction &I, bool withResult = true);

  private:
    void body(const Instruction &I);
    std::string ops(const Instruction &I, size_t from);
    void arguments(const Instruction &I, size_t from);
    void wrappingConversion(const Instruction &I);
    void conversion(const Instruction &I);
    void select(const Instruction &I);
    void construction(const Instruction &I);
    void fieldGet(const Instruction &I);
    void fieldSet(const Instruction &I);
    void globalLoad(const Instruction &I);
    void globalStore(const Instruction &I);
    void stringLiteral(const Instruction &I);
    void named(const Instruction &I);
    void optNone(const Instruction &I);
    void functionReference(const Instruction &I);
    void runtimeCall(const Instruction &I);
    void call(const Instruction &I);
    void bind(const Instruction &I);
    void anyObjectFrom(const Instruction &I);
    void tableCall(const Instruction &I);
    void boundCall(const Instruction &I);
    void ret(const Instruction &I);
    void branch(const Instruction &I);
    void conditionalBranch(const Instruction &I);
    void keyword(const Instruction &I);
    void typed(const Instruction &I);

    std::string &o_;
    ValueNames &names_;
};

} // namespace saqut::hir::printing
