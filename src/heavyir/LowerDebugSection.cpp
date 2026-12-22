#include "heavyir/LowerDebugSection.h"
#include <vector>

namespace saqut::hir::lowering {

namespace {

// The section as a struct type and its elements, filled entry by entry
class DebugSection {
  public:
    DebugSection(const LowerContext &context, DescriptorEmitter &descriptors, LiteralPool &literals)
        : hm_(context.source), out_(context.out), lt_(context.types), descriptors_(descriptors),
          literals_(literals),
          ft{lt_.arrayTy(lt_.i8(), 8), lt_.i32(), lt_.i32(), lt_.i32(), lt_.i32()},
          fe{out_.constBytes(std::string("SQDBG\0\0\0", 8)), literals_.i32k(1), nullptr, nullptr,
             literals_.i32k(0)} {}

    void emit() {
        const unsigned nt = addTypes();
        const unsigned nf = addFunctions();
        fe[2] = literals_.i32k(nt);
        fe[3] = literals_.i32k(nf);
        auto *g = out_.addGlobal("__saqut_debug", lt_.structTy(ft), true);
        g->linkage = L::Linkage::Export;
        g->section = ".saqut_debug";
        g->elems = std::move(fe);
    }

  private:
    L::Global *cstr(const std::string &v) {
        return out_.addString("saqut_debug.s" + std::to_string(++sn), v, true);
    }
    void ptrs(int n) {
        for (int i = 0; i < n; ++i)
            ft.push_back(lt_.ptr());
    }
    unsigned addTypes() {
        unsigned nt = 0;
        for (auto &d : hm_.types.defs()) {
            ptrs(4);
            fe.push_back(cstr(d->dbgName.empty() ? d->name : d->dbgName));
            fe.push_back(cstr(d->dbgKind));
            fe.push_back(descriptors_.desc(d->type));
            fe.push_back(cstr(d->name));
            ++nt;
        }
        return nt;
    }
    unsigned addFunctions() {
        unsigned nf = 0;
        for (auto &f : hm_.functions()) {
            if (f->isExtern || (f->dbgName.empty() && f->dbgKind.empty() && !f->dbgOwner))
                continue;
            ptrs(4);
            fe.push_back(cstr(f->dbgName.empty() ? f->name : f->dbgName));
            fe.push_back(cstr(f->dbgKind));
            fe.push_back(cstr(f->name));
            fe.push_back(f->dbgOwner
                             ? (L::Value *)cstr(f->dbgOwner->dbgName.empty() ? f->dbgOwner->name
                                                                             : f->dbgOwner->dbgName)
                             : (L::Value *)out_.constNull());
            ++nf;
        }
        return nf;
    }

    const Module &hm_;
    L::Module &out_;
    L::TypeContext &lt_;
    DescriptorEmitter &descriptors_;
    LiteralPool &literals_;
    std::vector<L::Type *> ft;
    std::vector<L::Value *> fe;
    unsigned sn = 0;
};

} // namespace

void emitSaqutDebug(const LowerContext &context, DescriptorEmitter &descriptors,
                    LiteralPool &literals) {
    DebugSection(context, descriptors, literals).emit();
}

} // namespace saqut::hir::lowering
