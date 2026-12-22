#include "heavyir/PrinterFunction.h"
#include "heavyir/PrinterInstruction.h"
#include "heavyir/PrinterText.h"

namespace saqut::hir::printing {

namespace {

void printVariables(std::string &o_, const Function *f_, ValueNames &names,
                    InstructionPrinter &instructions) {
    for (auto &v : f_->vars) {
        o_ += "  var " + v->type->str() + " " + names.name(v.get()) + " = ";
        if (v->initInst)
            instructions.print(*v->initInst, false);
        else
            o_ += v->uninit ? "uninit" : v->init ? names.name(v->init) : "?";
        o_ += locStr(v->loc) + "\n";
    }
}

void printBlocks(std::string &o_, const Function *f_, ValueNames &names,
                 InstructionPrinter &instructions) {
    for (size_t i = 0; i < f_->blocks.size(); ++i) {
        auto *b = f_->blocks[i].get();
        const char *ind = i ? "    " : "  ";
        if (i)
            o_ += "  " + names.block(b) + " {\n";
        for (auto &I : b->insts) {
            o_ += ind;
            instructions.print(*I);
            o_ += "\n";
        }
        if (i)
            o_ += "  }\n";
    }
}

} // namespace

void printBody(std::string &o_, const Function *f_, ValueNames &names) {
    InstructionPrinter instructions(o_, names);
    names.reserveEntry(f_->blocks[0].get());
    for (auto &b : f_->blocks)
        names.block(b.get());
    printVariables(o_, f_, names, instructions);
    printBlocks(o_, f_, names, instructions);
}

} // namespace saqut::hir::printing
