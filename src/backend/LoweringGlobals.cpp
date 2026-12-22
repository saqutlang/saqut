#include "backend/LoweringGlobals.h"
#include <llvm/IR/Constants.h>
#include <vector>

namespace saqut::backend::lowering {

using namespace saqut::lir;

void GlobalLowering::declareGlobal(const Global &g) {
    auto link = g.linkage == Linkage::Internal ? llvm::GlobalValue::InternalLinkage
                                               : llvm::GlobalValue::ExternalLinkage;
    auto *gv =
        new llvm::GlobalVariable(out_, types_.ty(g.valueType), g.isConstant, link, nullptr, g.name);
    if (g.align)
        gv->setAlignment(llvm::Align(g.align));
    if (!g.section.empty())
        gv->setSection(g.section);
    if (g.linkage == Linkage::Internal && g.isConstant)
        gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    maps_.globals[&g] = gv;
}

void GlobalLowering::initGlobal(const Global &g) {
    if (g.linkage == Linkage::Extern)
        return;
    auto *gv = maps_.globals[&g];
    auto *vt = types_.ty(g.valueType);
    llvm::Constant *init = nullptr;
    if (!g.bytes.empty())
        init = llvm::ConstantDataArray::get(ctx_, llvm::ArrayRef<uint8_t>(g.bytes));
    else if (!g.elems.empty()) {
        std::vector<llvm::Constant *> cs;
        for (auto *e : g.elems)
            cs.push_back(llvm::cast<llvm::Constant>(values_.val(e)));
        if (auto *st = llvm::dyn_cast<llvm::StructType>(vt))
            init = llvm::ConstantStruct::get(st, cs);
        else
            init = llvm::ConstantArray::get(llvm::cast<llvm::ArrayType>(vt), cs);
    } else if (g.init)
        init = llvm::cast<llvm::Constant>(values_.val(g.init));
    else
        init = llvm::Constant::getNullValue(vt);
    gv->setInitializer(init);
}

} // namespace saqut::backend::lowering
