// The lowering of a module: owns the parts and runs them in order (the order fixes the order of the
// LightIR globals and functions).
#include "heavyir/Lower.h"

#include "heavyir/CycleAnalysis.h"
#include "heavyir/LowerDebugSection.h"
#include "heavyir/LowerDebugTypes.h"
#include "heavyir/LowerFunction.h"

namespace saqut::hir {

namespace lowering {

namespace {

class ModuleLowering {
  public:
    ModuleLowering(const Module &m, const LowerOptions &o)
        : hm_(m), opts_(o), cycles_(m), out_(std::make_unique<L::Module>(m.name)), b_(*out_),
          context_{hm_, opts_, *out_, b_, out_->types}, layout_(out_->types),
          runtime_(context_, layout_), literals_(context_, layout_, runtime_),
          flow_(context_, literals_, runtime_), isolate_(context_, layout_, flow_, runtime_),
          values_(context_, layout_, literals_, flow_), arrays_(context_, layout_, flow_),
          counters_(context_, runtime_, flow_, isolate_, values_, cycles_), drops_(context_),
          dropBodies_(context_, layout_, drops_, flow_, counters_, arrays_),
          descriptors_(context_, layout_, literals_, runtime_, cycles_, funcs_, drops_),
          debugTypes_(context_, layout_),
          functions_(context_, layout_, flow_, values_, arrays_, counters_, descriptors_, literals_,
                     runtime_, isolate_, debugTypes_, funcs_) {}

    std::unique_ptr<L::Module> run() {
        if (opts_.debug || opts_.profile || opts_.linesForRemarks)
            for (auto &f : hm_.files)
                out_->addFile(f); // file indices are exactly the same
        out_->profile = opts_.profile;
        out_->lineTablesOnly = (opts_.profile || opts_.linesForRemarks) && !opts_.debug;
        out_->linesForRemarks = opts_.linesForRemarks;
        runtime_.declareRuntime();
        // module-level variables: one zero-initialized static each; the prefix keeps them apart
        // from functions with the same name
        isolate_.layoutGlobals(hm_);
        // functions first: a descriptor's function tables hold their addresses
        for (auto &f : hm_.functions())
            declare(*f);
        // The descriptor of every defined obj/struct type is always produced (even if unused)
        for (auto &d : hm_.types.defs())
            descriptors_.desc(d->type);
        for (auto &f : hm_.functions())
            if (!f->isExtern)
                functions_.define(*f);
        dropBodies_.defineAll();
        if (opts_.debug)
            emitSaqutDebug(context_, descriptors_, literals_);
        return std::move(out_);
    }

  private:
    void declare(const Function &f);

    const Module &hm_;
    LowerOptions opts_;
    CycleAnalysis cycles_;
    std::unique_ptr<L::Module> out_;
    L::Builder b_;
    LowerContext context_;
    FunctionMap funcs_;
    TypeLayout layout_;
    RuntimeDeclarations runtime_;
    LiteralPool literals_;
    BlockFlow flow_;
    IsolateAccess isolate_;
    ValueBindings values_;
    ArrayAccess arrays_;
    Counters counters_;
    DropRegistry drops_;
    DropEmitter dropBodies_;
    DescriptorEmitter descriptors_;
    DebugTypes debugTypes_;
    FunctionLowering functions_;
};

void ModuleLowering::declare(const Function &f) {
    std::vector<L::Type *> ps;
    for (auto &p : f.params)
        ps.push_back(layout_.ty(p->type));
    auto *lf = out_->addFunction(f.name, layout_.ty(f.retType), ps,
                                 f.isExtern ? L::Linkage::Extern : L::Linkage::Export);
    for (size_t i = 0; i < f.params.size(); ++i)
        lf->args[i]->name = f.params[i]->name;
    if (f.alwaysInline)
        lf->attrs |= L::FnAttr::AlwaysInline;
    // The for-each over a string calls this for letters that are not ASCII (runtime/letters.h).
    // It writes nothing and always returns, so a loop around it (`as uint[]`) keeps its loads
    // outside.
    if (f.isExtern && f.name == "rt_string_letter")
        lf->attrs |= L::FnAttr::ReadOnly | L::FnAttr::Returns;
    if (opts_.debug) {
        lf->loc = {f.loc.file, f.loc.line, f.loc.col};
        lf->dbgName = f.dbgName;
        lf->dbgOwner = f.dbgOwner ? debugTypes_.diDef(f.dbgOwner) : nullptr;
        lf->dbgSelf = f.dbgSelf;
        lf->dbgRet = debugTypes_.diOf(f.retType);
        for (auto &p : f.params)
            lf->dbgParams.push_back(debugTypes_.diOf(p->type));
    }
    if (opts_.profile || opts_.linesForRemarks) {
        lf->loc = {f.loc.file, f.definitionLine, 0};
        lf->dbgName = f.dbgName;
    }
    funcs_[&f] = lf;
}

} // namespace

} // namespace lowering

std::unique_ptr<lir::Module> lower(const Module &m, const LowerOptions &o) {
    return lowering::ModuleLowering(m, o).run();
}

} // namespace saqut::hir
