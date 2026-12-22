#include "backend/Lowering.h"

#include "support/CompilerMutation.h"

#include <llvm/BinaryFormat/Dwarf.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DIBuilder.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/ModRef.h>
#include <llvm/TargetParser/Triple.h>

#include <unordered_map>
#include <unordered_set>

namespace saqut::backend {

using namespace saqut::lir;

namespace {

class Lowerer {
public:
    Lowerer(const lir::Module &m, llvm::LLVMContext &ctx, const TargetAttrs &target)
        : src_(m), ctx_(ctx), target_(target), out_(std::make_unique<llvm::Module>(m.name, ctx)), b_(ctx) {
        if (!target.triple.empty()) out_->setTargetTriple(llvm::Triple(target.triple));
        if (!target.dataLayout.empty()) out_->setDataLayout(target.dataLayout);
    }

    std::unique_ptr<llvm::Module> run() {
        if (!src_.files.empty()) initDebug();
        for (auto &f : src_.functions()) declare(*f);
        for (auto &g : src_.globals()) declareGlobal(*g);
        for (auto &g : src_.globals()) initGlobal(*g);
        for (auto &f : src_.functions())
            if (!f->isDeclaration()) define(*f);
        if (dib_) dib_->finalize();
        return std::move(out_);
    }

private:
    const lir::Module &src_;
    llvm::LLVMContext &ctx_;
    const TargetAttrs &target_;
    std::unique_ptr<llvm::Module> out_;
    llvm::IRBuilder<> b_;

    std::unordered_map<const Type *, llvm::Type *> types_;
    std::unordered_map<const Function *, llvm::Function *> funcs_;
    std::unordered_map<const Global *, llvm::GlobalVariable *> globals_;
    std::unordered_map<const Value *, llvm::Value *> vals_;
    std::unordered_map<const BasicBlock *, llvm::BasicBlock *> blocks_;
    std::unordered_map<const Variable *, llvm::AllocaInst *> vars_;

    // per-function state
    const Function *curFn_ = nullptr;
    llvm::Value *gcFrame_ = nullptr;
    llvm::StructType *gcFrameTy_ = nullptr;

    // debug
    std::unique_ptr<llvm::DIBuilder> dib_;
    llvm::DIFile *diFile_ = nullptr;           // the function's file
    llvm::DINamespace *diNs_ = nullptr;          // all saQut types live in this namespace (the module name in the future)
    std::vector<llvm::DIFile *> diFiles_;       // parallel to Module::files (0-based)
    std::unordered_map<unsigned, llvm::DILexicalBlockFile *> lexFiles_; // locations coming from another file
    llvm::DISubprogram *curSP_ = nullptr;
    std::unordered_map<const Type *, llvm::DIType *> diTypes_;
    std::unordered_map<const DIType *, llvm::DIType *> diModel_; // LightIR debug types -> DWARF

    // ------------------------------------------------------------ types
    llvm::Type *ty(const Type *t) {
        auto it = types_.find(t);
        if (it != types_.end()) return it->second;
        llvm::Type *r = nullptr;
        switch (t->kind) {
        case TypeKind::Void: r = llvm::Type::getVoidTy(ctx_); break;
        case TypeKind::Int: r = llvm::IntegerType::get(ctx_, t->bits); break;
        case TypeKind::Float: r = t->bits == 32 ? llvm::Type::getFloatTy(ctx_) : llvm::Type::getDoubleTy(ctx_); break;
        case TypeKind::Ptr: r = ptrTy(); break;
        case TypeKind::Dec: r = llvm::Type::getInt128Ty(ctx_); break;
        case TypeKind::Array: r = llvm::ArrayType::get(ty(t->elem), t->count); break;
        case TypeKind::Struct: {
            std::vector<llvm::Type *> fs;
            for (auto *f : t->fields) fs.push_back(ty(f));
            r = t->name.empty() ? (llvm::Type *)llvm::StructType::get(ctx_, fs)
                                : (llvm::Type *)llvm::StructType::create(ctx_, fs, t->name);
            break;
        }
        case TypeKind::Func: r = fnTy(t); break;
        }
        types_[t] = r;
        return r;
    }

    llvm::FunctionType *fnTy(const Type *t) {
        std::vector<llvm::Type *> ps;
        for (auto *p : t->fields) ps.push_back(ty(p));
        return llvm::FunctionType::get(ty(t->elem), ps, false);
    }

    llvm::PointerType *ptrTy() { return llvm::PointerType::get(ctx_, 0); }
    llvm::Type *i256() { return llvm::IntegerType::get(ctx_, 256); }
    llvm::Type *i64() { return llvm::Type::getInt64Ty(ctx_); }

    // ------------------------------------------------------------ debug (DWARF)
    void initDebug() {
        dib_ = std::make_unique<llvm::DIBuilder>(*out_);
        for (auto &path : src_.files) {
            auto slash = path.find_last_of('/');
            std::string dir = slash == std::string::npos ? "." : path.substr(0, slash);
            std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
            diFiles_.push_back(dib_->createFile(name, dir));
        }
        diNs_ = dib_->createNameSpace(nullptr, "saqut", false);
        dib_->createCompileUnit(llvm::DISourceLanguageName(llvm::dwarf::DW_LANG_C), diFiles_[0], "saqut",
                                target_.optimized, "", 0);
        out_->addModuleFlag(llvm::Module::Warning, "Debug Info Version", llvm::DEBUG_METADATA_VERSION);
        out_->addModuleFlag(llvm::Module::Warning, "Dwarf Version", 5);
    }

    // ---- LightIR debug type model -> DWARF
    llvm::DIType *diOf(const DIType *t) {
        if (!t) return nullptr;
        auto it = diModel_.find(t);
        if (it != diModel_.end()) return it->second;
        auto &DL = out_->getDataLayout();
        llvm::DIType *r = nullptr;
        switch (t->kind) {
        case DIType::Kind::Basic: {
            unsigned enc = t->enc == DIType::Enc::Signed ? llvm::dwarf::DW_ATE_signed
                         : t->enc == DIType::Enc::Unsigned ? llvm::dwarf::DW_ATE_unsigned
                         : t->enc == DIType::Enc::Float ? llvm::dwarf::DW_ATE_float
                         : t->enc == DIType::Enc::Bool ? llvm::dwarf::DW_ATE_boolean
                                                       : llvm::dwarf::DW_ATE_signed_char;
            r = dib_->createBasicType(t->name, t->bits, enc);
            break;
        }
        case DIType::Kind::Pointer:
            r = dib_->createPointerType(diOf(t->target), 64, 0, std::nullopt, t->name);
            break;
        case DIType::Kind::FlexArray: { // an array whose length is kept in memory (no count)
            auto *sub = dib_->getOrCreateSubrange(0, (int64_t)-1);
            auto *e = diOf(t->target);
            r = dib_->createArrayType(0, e ? e->getAlignInBits() : 8, e, dib_->getOrCreateArray({sub}));
            break;
        }
        case DIType::Kind::Struct: {
            // for self-referencing types, first a temporary composite, then the real one
            unsigned tag = t->isClass ? llvm::dwarf::DW_TAG_class_type : llvm::dwarf::DW_TAG_structure_type;
            auto *st = llvm::cast<llvm::StructType>(ty(t->layout));
            auto *lay = DL.getStructLayout(st);
            auto *tmp = dib_->createReplaceableCompositeType(tag, t->name, diNs_, diFiles_[0], 0, 0,
                                                             lay->getSizeInBits(), DL.getABITypeAlign(st).value() * 8,
                                                             llvm::DINode::FlagZero, t->name);
            diModel_[t] = tmp;
            std::vector<llvm::Metadata *> members;
            for (auto &m : t->members) {
                auto *ft = st->getElementType(m.field);
                members.push_back(dib_->createMemberType(
                    tmp, m.name, diFiles_[0], 0, DL.getTypeSizeInBits(ft), DL.getABITypeAlign(ft).value() * 8,
                    lay->getElementOffsetInBits(m.field),
                    m.artificial ? llvm::DINode::FlagArtificial : llvm::DINode::FlagZero, diOf(m.type)));
            }
            auto elems = dib_->getOrCreateArray(members);
            llvm::DICompositeType *real =
                t->isClass ? dib_->createClassType(diNs_, t->name, diFiles_[0], 0, lay->getSizeInBits(),
                                                   DL.getABITypeAlign(st).value() * 8, 0, llvm::DINode::FlagZero,
                                                   nullptr, elems, 0, nullptr, nullptr, t->name)
                           : dib_->createStructType(diNs_, t->name, diFiles_[0], 0, lay->getSizeInBits(),
                                                    DL.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero, nullptr,
                                                    elems, 0, nullptr, t->name);
            // all uses of the temporary node (member scopes, self pointers) are redirected to the real one
            r = dib_->replaceTemporary(llvm::TempDIType(tmp), real);
            break;
        }
        }
        diModel_[t] = r;
        return r;
    }

    llvm::DIType *diTy(const Type *t) {
        auto it = diTypes_.find(t);
        if (it != diTypes_.end()) return it->second;
        llvm::DIType *r = nullptr;
        auto &DL = out_->getDataLayout();
        switch (t->kind) {
        case TypeKind::Void: r = nullptr; break;
        case TypeKind::Int:
            r = t->bits == 1 ? dib_->createBasicType("bool", 8, llvm::dwarf::DW_ATE_boolean)
                             : dib_->createBasicType("i" + std::to_string(t->bits), t->bits, llvm::dwarf::DW_ATE_signed);
            break;
        case TypeKind::Float: r = dib_->createBasicType(t->str(), t->bits, llvm::dwarf::DW_ATE_float); break;
        case TypeKind::Ptr:
        case TypeKind::Func: r = dib_->createPointerType(nullptr, 64); break;
        // gdb shows the raw i128; the real value = raw / 10^18 (a pretty-printer in the future)
        case TypeKind::Dec: r = dib_->createBasicType("dec", 128, llvm::dwarf::DW_ATE_signed); break;
        case TypeKind::Array: {
            auto *sub = dib_->getOrCreateSubrange(0, (int64_t)t->count);
            r = dib_->createArrayType(DL.getTypeAllocSizeInBits(ty(t)), DL.getABITypeAlign(ty(t)).value() * 8,
                                      diTy(t->elem), dib_->getOrCreateArray({sub}));
            break;
        }
        case TypeKind::Struct: {
            auto *st = llvm::cast<llvm::StructType>(ty(t));
            auto *layout = DL.getStructLayout(st);
            std::vector<llvm::Metadata *> members;
            for (size_t i = 0; i < t->fields.size(); ++i) {
                auto *ft = ty(t->fields[i]);
                members.push_back(dib_->createMemberType(
                    nullptr, "f" + std::to_string(i), diFile_, 0, DL.getTypeSizeInBits(ft),
                    DL.getABITypeAlign(ft).value() * 8, layout->getElementOffsetInBits(i), llvm::DINode::FlagZero,
                    diTy(t->fields[i])));
            }
            r = dib_->createStructType(nullptr, t->name.empty() ? "struct" : t->name, diFile_, 0,
                                       layout->getSizeInBits(), DL.getABITypeAlign(st).value() * 8,
                                       llvm::DINode::FlagZero, nullptr, dib_->getOrCreateArray(members));
            break;
        }
        }
        diTypes_[t] = r;
        return r;
    }

    llvm::DIFile *diFileFor(unsigned file) {
        return file >= 1 && file <= diFiles_.size() ? diFiles_[file - 1] : diFiles_[0];
    }

    // Scope of a location: the subprogram if it is in the same file as the function, otherwise a "lexical block file" attached to it
    llvm::DILocation *diLoc(const SrcLoc &loc) {
        if (!loc.valid()) return llvm::DILocation::get(ctx_, curFn_->loc.line, 0, curSP_);
        llvm::DIScope *scope = curSP_;
        if (diFileFor(loc.file) != diFile_) {
            auto &lb = lexFiles_[loc.file];
            if (!lb || lb->getScope() != curSP_) lb = dib_->createLexicalBlockFile(curSP_, diFileFor(loc.file));
            scope = lb;
        }
        return llvm::DILocation::get(ctx_, loc.line, loc.col, scope);
    }

    void setLoc(const SrcLoc &loc) {
        if (!curSP_) return;
        b_.SetCurrentDebugLocation(diLoc(loc));
    }

    // ------------------------------------------------------------ globals
    void declareGlobal(const Global &g) {
        auto link = g.linkage == Linkage::Internal ? llvm::GlobalValue::InternalLinkage
                                                   : llvm::GlobalValue::ExternalLinkage;
        auto *gv = new llvm::GlobalVariable(*out_, ty(g.valueType), g.isConstant, link, nullptr, g.name);
        if (g.align) gv->setAlignment(llvm::Align(g.align));
        if (!g.section.empty()) gv->setSection(g.section);
        if (g.linkage == Linkage::Internal && g.isConstant) gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
        globals_[&g] = gv;
    }

    void initGlobal(const Global &g) {
        if (g.linkage == Linkage::Extern) return;
        auto *gv = globals_[&g];
        auto *vt = ty(g.valueType);
        llvm::Constant *init = nullptr;
        if (!g.bytes.empty()) init = llvm::ConstantDataArray::get(ctx_, llvm::ArrayRef<uint8_t>(g.bytes));
        else if (!g.elems.empty()) {
            std::vector<llvm::Constant *> cs;
            for (auto *e : g.elems) cs.push_back(llvm::cast<llvm::Constant>(val(e)));
            if (auto *st = llvm::dyn_cast<llvm::StructType>(vt)) init = llvm::ConstantStruct::get(st, cs);
            else init = llvm::ConstantArray::get(llvm::cast<llvm::ArrayType>(vt), cs);
        } else if (g.init) init = llvm::cast<llvm::Constant>(val(g.init));
        else init = llvm::Constant::getNullValue(vt);
        gv->setInitializer(init);
    }

    // ------------------------------------------------------------ functions
    void declare(const Function &f) {
        auto *ft = fnTy(f.funcType());
        auto link = f.linkage == Linkage::Internal ? llvm::Function::InternalLinkage : llvm::Function::ExternalLinkage;
        auto *F = llvm::Function::Create(ft, link, f.name, *out_);
        if (f.cc == CallConv::Fast) F->setCallingConv(llvm::CallingConv::Fast);

        // The language has no exceptions: do not generate unwind tables/landing pads
        F->addFnAttr(llvm::Attribute::NoUnwind);
        if (f.attrs & FnAttr::NoInline) F->addFnAttr(llvm::Attribute::NoInline);
        if (f.attrs & FnAttr::AlwaysInline) F->addFnAttr(llvm::Attribute::AlwaysInline);
        if (f.attrs & FnAttr::Cold) F->addFnAttr(llvm::Attribute::Cold);
        if (f.attrs & FnAttr::InlineHint) F->addFnAttr(llvm::Attribute::InlineHint);
        if (f.attrs & FnAttr::Hot) F->addFnAttr(llvm::Attribute::Hot);
        if (f.attrs & FnAttr::NoReturn) F->addFnAttr(llvm::Attribute::NoReturn);
        if (f.attrs & FnAttr::MinSize) F->addFnAttr(llvm::Attribute::MinSize);
        if (f.attrs & FnAttr::ReadNone) F->setDoesNotAccessMemory();
        else if (f.attrs & FnAttr::ReadOnly) F->setOnlyReadsMemory();

        for (size_t i = 0; i < f.paramAttrs.size(); ++i) {
            auto &p = f.paramAttrs[i];
            if (p.noAlias) F->addParamAttr(i, llvm::Attribute::NoAlias);
            if (p.nonNull) F->addParamAttr(i, llvm::Attribute::NonNull);
            if (p.readOnly) F->addParamAttr(i, llvm::Attribute::ReadOnly);
            if (p.noCapture) F->addParamAttr(i, llvm::Attribute::getWithCaptureInfo(ctx_, llvm::CaptureInfo::none()));
            if (p.dereferenceable) F->addDereferenceableParamAttr(i, p.dereferenceable);
            if (p.align) F->addParamAttr(i, llvm::Attribute::getWithAlignment(ctx_, llvm::Align(p.align)));
        }

        if (!f.isDeclaration()) {
            if (!target_.cpu.empty()) F->addFnAttr("target-cpu", target_.cpu);
            if (!target_.features.empty()) F->addFnAttr("target-features", target_.features);
            // keep the frame pointer if there is debug or a GC frame (for stack walk/backtrace)
            if (f.gcSlots || dib_) F->addFnAttr("frame-pointer", "all");
            // debug: an asynchronous unwind table (.eh_frame). LLVM does not produce it for nounwind functions;
            // the debugger uses it to recognize the return frame when stepping over a call (next).
            if (dib_) F->setUWTableKind(llvm::UWTableKind::Async);
        }
        for (size_t i = 0; i < f.args.size(); ++i) {
            if (!f.args[i]->name.empty()) F->getArg(i)->setName(f.args[i]->name);
            vals_[f.args[i].get()] = F->getArg(i);
        }
        funcs_[&f] = F;
    }

    void define(const Function &f) {
        auto *F = funcs_[&f];
        curFn_ = &f;
        curSP_ = nullptr;
        gcFrame_ = nullptr;
        b_.SetCurrentDebugLocation(llvm::DebugLoc());

        for (auto &bb : f.blocks) blocks_[bb.get()] = llvm::BasicBlock::Create(ctx_, bb->name, F);
        auto *entry = blocks_[f.blocks[0].get()];

        if (dib_) {
            diFile_ = diFileFor(f.loc.file);
            lexFiles_.clear();
            // debug types: those the upper layer gave, otherwise derived from the LightIR type
            auto argDI = [&](size_t i) -> llvm::DIType * {
                llvm::DIType *t = i < f.dbgParams.size() && f.dbgParams[i] ? diOf(f.dbgParams[i]) : diTy(f.args[i]->type);
                if ((int)i == f.dbgSelf) t = dib_->createObjectPointerType(t, true); // like C++ 'this': artificial
                return t;
            };
            std::vector<llvm::Metadata *> sig{f.dbgRet ? diOf(f.dbgRet) : diTy(f.retType)};
            for (size_t i = 0; i < f.args.size(); ++i) sig.push_back(argDI(i));
            auto spFlags = llvm::DISubprogram::SPFlagDefinition |
                           (target_.optimized ? llvm::DISubprogram::SPFlagOptimized : llvm::DISubprogram::SPFlagZero);
            if (f.linkage == Linkage::Internal) spFlags |= llvm::DISubprogram::SPFlagLocalToUnit;
            // name = visible name ("Panel.rect"), linkage name = the IR name; for a method the scope is the owner class
            llvm::DIScope *scope = f.dbgOwner ? (llvm::DIScope *)diOf(f.dbgOwner) : (llvm::DIScope *)diFile_;
            curSP_ = dib_->createFunction(scope, f.dbgName.empty() ? f.name : f.dbgName, f.name, diFile_, f.loc.line,
                                          dib_->createSubroutineType(dib_->getOrCreateTypeArray(sig)), f.loc.line,
                                          llvm::DINode::FlagPrototyped, spFlags);
            F->setSubprogram(curSP_);
            // named parameters: like Clang, written to a stack slot and bound with dbg.declare
            // (readable at every point at -O0; at -O1+ mem2reg removes the slot)
            llvm::IRBuilder<> pb(entry);
            for (size_t i = 0; i < f.args.size(); ++i)
                if (!f.args[i]->name.empty()) {
                    auto flags = (int)i == f.dbgSelf ? (llvm::DINode::FlagArtificial | llvm::DINode::FlagObjectPointer)
                                                     : llvm::DINode::FlagZero;
                    auto *v = dib_->createParameterVariable(curSP_, f.args[i]->name, i + 1, diFile_, f.loc.line,
                                                            argDI(i), true, flags);
                    auto *slot = pb.CreateAlloca(F->getArg(i)->getType(), nullptr, f.args[i]->name + ".addr");
                    pb.CreateStore(F->getArg(i), slot);
                    dib_->insertDeclare(slot, v, dib_->createExpression(),
                                        llvm::DILocation::get(ctx_, f.loc.line, 0, curSP_), entry);
                }
        }

        // $variables: an alloca in entry (+ a DWARF local variable + the initial value).
        // mem2reg/SROA turns them into registers (SSA).
        b_.SetInsertPoint(entry);
        vars_.clear();
        for (auto &v : f.vars) {
            setLoc(v->loc);
            auto *A = b_.CreateAlloca(ty(v->type), nullptr, v->name);
            vars_[v.get()] = A;
            if (dib_ && !v->dbgArtificial) { // artificial variables are never written to DWARF
                auto *dv = dib_->createAutoVariable(curSP_, v->dbgName.empty() ? v->name : v->dbgName,
                                                    diFileFor(v->loc.file), v->loc.valid() ? v->loc.line : f.loc.line,
                                                    v->dbgType ? diOf(v->dbgType) : diTy(v->type), true);
                dib_->insertDeclare(A, dv, dib_->createExpression(), diLoc(v->loc), entry);
            }
        }
        // The initial values belong to no statement (line 0): with the line of the declaration a
        // debugger would take them for the body.
        if (curSP_) b_.SetCurrentDebugLocation(llvm::DILocation::get(ctx_, 0, 0, curSP_));
        for (auto &v : f.vars)
            if (v->init) {
                b_.CreateStore(val(v->init), vars_[v.get()]);
            }

        if (f.gcSlots) emitGcPrologue(f, F);

        // %temporaries are block-local, so the blocks can be processed in text order
        std::unordered_set<const BasicBlock *> headers = loopHeaders(f);
        SrcLoc previous; // of the last instruction of the block before this one
        for (auto &bb : f.blocks) {
            b_.SetInsertPoint(blocks_[bb.get()]);
            // The code that joins branches or steps a loop (`if.end`, `each.step`) carries the location
            // of the statement before it, which may never have run: no line for it, or a debugger stops
            // on a body that is not executed. A loop header keeps it: it is where each turn stops.
            // mutation 295: joins keep the line of the statement before them
            bool glue = !headers.count(bb.get()) && previous.valid() && compilerMutation() != 295;
            for (auto &I : bb->insts) {
                glue = glue && I->loc.file == previous.file && I->loc.line == previous.line &&
                       I->loc.col == previous.col;
                if (glue && curSP_)
                    b_.SetCurrentDebugLocation(llvm::DILocation::get(ctx_, 0, 0, curSP_));
                else
                    setLoc(I->loc);
                auto *v = inst(*I);
                if (I->dest) b_.CreateStore(v, vars_.at(I->dest));
                else if (v) vals_[I.get()] = v;
            }
            if (!bb->insts.empty())
                previous = bb->insts.back()->loc;
        }
        // unreachable blocks: close them with unreachable to keep the LLVM verifier happy
        for (auto &bb : f.blocks) {
            auto *B = blocks_[bb.get()];
            if (B->empty()) {
                b_.SetInsertPoint(B);
                b_.CreateUnreachable();
            }
        }
        if (dib_) dib_->finalizeSubprogram(curSP_);
    }

    // The blocks that a later block (or the block itself) branches back to.
    static std::unordered_set<const BasicBlock *> loopHeaders(const Function &f) {
        std::unordered_set<const BasicBlock *> before, headers;
        for (auto &bb : f.blocks) {
            before.insert(bb.get());
            for (auto &I : bb->insts)
                for (const BasicBlock *target : I->blocks)
                    if (before.count(target))
                        headers.insert(target);
        }
        return headers;
    }

    // ------------------------------------------------------------ shadow stack
    //   frame = alloca { ptr prev, i64 count, [N x ptr] roots }
    //   frame.prev = ctx->top ; frame.count = N ; roots = null ; ctx->top = frame
    // Before every ret: ctx->top = frame.prev
    // Since the frame address is written to ctx, the frame counts as "escaped"; LLVM cannot keep the roots
    // in registers across calls: the GC sees the right value at every safepoint.
    // ctx is per thread/task, so the chain is thread-safe (not global).
    void emitGcPrologue(const Function &f, llvm::Function *F) {
        gcFrameTy_ = llvm::StructType::get(ctx_, {ptrTy(), i64(), llvm::ArrayType::get(ptrTy(), f.gcSlots)});
        b_.SetInsertPoint(&F->getEntryBlock());
        setLoc(f.loc);
        gcFrame_ = b_.CreateAlloca(gcFrameTy_, nullptr, "gc.frame");
        auto *ctx = F->getArg(f.gcCtxArg);
        auto *prev = b_.CreateLoad(ptrTy(), ctx, "gc.prev");
        b_.CreateStore(prev, b_.CreateStructGEP(gcFrameTy_, gcFrame_, 0));
        b_.CreateStore(llvm::ConstantInt::get(i64(), f.gcSlots), b_.CreateStructGEP(gcFrameTy_, gcFrame_, 1));
        b_.CreateStore(llvm::Constant::getNullValue(llvm::ArrayType::get(ptrTy(), f.gcSlots)),
                       b_.CreateStructGEP(gcFrameTy_, gcFrame_, 2));
        b_.CreateStore(gcFrame_, ctx);
    }

    void emitGcEpilogue() {
        auto *prev = b_.CreateLoad(ptrTy(), b_.CreateStructGEP(gcFrameTy_, gcFrame_, 0));
        b_.CreateStore(prev, funcs_[curFn_]->getArg(curFn_->gcCtxArg));
    }

    llvm::Value *gcSlotPtr(unsigned slot) {
        return b_.CreateInBoundsGEP(gcFrameTy_, gcFrame_, {b_.getInt32(0), b_.getInt32(2), b_.getInt32(slot)});
    }

    // ------------------------------------------------------------ values
    llvm::Value *val(const Value *v) {
        switch (v->vkind) {
        case ValueKind::ConstInt: {
            auto *c = static_cast<const ConstInt *>(v);
            uint64_t words[2] = {(uint64_t)c->value, (uint64_t)(c->value >> 64)};
            return llvm::ConstantInt::get(ctx_, llvm::APInt(c->type->bits, llvm::ArrayRef<uint64_t>(words, 2)));
        }
        case ValueKind::ConstFloat:
            return llvm::ConstantFP::get(ty(v->type), static_cast<const ConstFloat *>(v)->value);
        case ValueKind::ConstDec: {
            auto raw = (u128) static_cast<const ConstDec *>(v)->raw;
            uint64_t words[2] = {(uint64_t)raw, (uint64_t)(raw >> 64)};
            return llvm::ConstantInt::get(ctx_, llvm::APInt(128, llvm::ArrayRef<uint64_t>(words, 2)));
        }
        case ValueKind::ConstZero: return llvm::Constant::getNullValue(ty(v->type));
        case ValueKind::ConstBytes: {
            auto &b = static_cast<const ConstBytes *>(v)->bytes;
            return llvm::ConstantDataArray::get(ctx_, llvm::ArrayRef<uint8_t>((const uint8_t *)b.data(), b.size()));
        }
        case ValueKind::ConstSizeOf:
            return llvm::ConstantInt::get(i64(), out_->getDataLayout().getTypeAllocSize(ty(static_cast<const ConstSizeOf *>(v)->of)));
        case ValueKind::ConstOffsetOf: {
            auto *c = static_cast<const ConstOffsetOf *>(v);
            auto *st = llvm::cast<llvm::StructType>(ty(c->of));
            return llvm::ConstantInt::get(i64(), out_->getDataLayout().getStructLayout(st)->getElementOffset(c->field));
        }
        case ValueKind::ConstFunc: return funcs_.at(static_cast<const ConstFunc *>(v)->func);
        case ValueKind::Global: return globals_.at(static_cast<const Global *>(v));
        case ValueKind::Variable: { // reading $x = load
            auto *var = static_cast<const Variable *>(v);
            return b_.CreateLoad(ty(var->type), vars_.at(var), var->name);
        }
        default: return vals_.at(v);
        }
    }

    static llvm::CmpInst::Predicate pred(Pred p) {
        using P = llvm::CmpInst::Predicate;
        switch (p) {
        case Pred::EQ: return P::ICMP_EQ;   case Pred::NE: return P::ICMP_NE;
        case Pred::SLT: return P::ICMP_SLT; case Pred::SLE: return P::ICMP_SLE;
        case Pred::SGT: return P::ICMP_SGT; case Pred::SGE: return P::ICMP_SGE;
        case Pred::ULT: return P::ICMP_ULT; case Pred::ULE: return P::ICMP_ULE;
        case Pred::UGT: return P::ICMP_UGT; case Pred::UGE: return P::ICMP_UGE;
        case Pred::OEQ: return P::FCMP_OEQ; case Pred::ONE: return P::FCMP_ONE;
        case Pred::OLT: return P::FCMP_OLT; case Pred::OLE: return P::FCMP_OLE;
        case Pred::OGT: return P::FCMP_OGT; case Pred::OGE: return P::FCMP_OGE;
        case Pred::UNO: return P::FCMP_UNO; case Pred::ORD: return P::FCMP_ORD;
        case Pred::None: break;
        }
        return P::BAD_ICMP_PREDICATE;
    }

    static llvm::AtomicOrdering ordering(Ordering o) {
        switch (o) {
        case Ordering::NotAtomic: return llvm::AtomicOrdering::NotAtomic;
        case Ordering::Relaxed: return llvm::AtomicOrdering::Monotonic;
        case Ordering::Acquire: return llvm::AtomicOrdering::Acquire;
        case Ordering::Release: return llvm::AtomicOrdering::Release;
        case Ordering::AcqRel: return llvm::AtomicOrdering::AcquireRelease;
        case Ordering::SeqCst: return llvm::AtomicOrdering::SequentiallyConsistent;
        }
        return llvm::AtomicOrdering::SequentiallyConsistent;
    }

    // the cmpxchg failure ordering cannot contain release
    static llvm::AtomicOrdering failureOrdering(Ordering o) {
        switch (o) {
        case Ordering::Release: return llvm::AtomicOrdering::Monotonic;
        case Ordering::AcqRel: return llvm::AtomicOrdering::Acquire;
        default: return ordering(o);
        }
    }

    static llvm::AtomicRMWInst::BinOp rmwOp(RMWOp o) {
        using B = llvm::AtomicRMWInst::BinOp;
        switch (o) {
        case RMWOp::Xchg: return B::Xchg; case RMWOp::Add: return B::Add;
        case RMWOp::Sub: return B::Sub;   case RMWOp::And: return B::And;
        case RMWOp::Or: return B::Or;     case RMWOp::Xor: return B::Xor;
        case RMWOp::Max: return B::Max;   case RMWOp::Min: return B::Min;
        case RMWOp::UMax: return B::UMax; case RMWOp::UMin: return B::UMin;
        }
        return B::Add;
    }

    // x / d (unsigned, d constant), Granlund-Montgomery: q = (x * M) >> (N + l)
    //   N: the maximum number of bits of x, l = ceil(log2 d), M = ceil(2^(N+l) / d)
    // Without a division instruction or a library call, only a multiplication + shift.
    llvm::Value *udivConst(llvm::Value *x, const llvm::APInt &dIn, unsigned N) {
        auto *t = x->getType();
        unsigned l = dIn.ceilLogBase2();
        unsigned W = ((2 * N + l + 1) + 63) / 64 * 64;
        llvm::APInt d = dIn.zext(W);
        llvm::APInt pow = llvm::APInt::getOneBitSet(W, N + l);
        llvm::APInt M = pow.udiv(d);
        if (!(M * d == pow)) M += 1;
        auto *wt = llvm::IntegerType::get(ctx_, W);
        auto *p = b_.CreateMul(b_.CreateZExt(x, wt), llvm::ConstantInt::get(wt, M), "", true, false);
        return b_.CreateTrunc(b_.CreateLShr(p, N + l), t);
    }

    // Signed constant division rounding toward zero (sdiv semantics); branch-free.
    llvm::Value *sdivConst(llvm::Value *x, const llvm::APInt &d, unsigned N, const std::string &n = "") {
        auto *zero = llvm::ConstantInt::get(x->getType(), 0);
        auto *neg = b_.CreateICmpSLT(x, zero);
        auto *ax = b_.CreateSelect(neg, b_.CreateSub(zero, x), x);
        auto *q = udivConst(ax, d, N);
        return b_.CreateSelect(neg, b_.CreateSub(zero, q), q, n);
    }

    llvm::Constant *decOne(llvm::Type *t) { return llvm::ConstantInt::get(t, (uint64_t)DEC_ONE); }

    // ------------------------------------------------------------ syscall
    // A low-level escape hatch: the runtime's OS layer normally uses libc;
    // this op is only for places libc does not wrap or wraps slowly (io_uring_enter, futex...).
    llvm::Value *syscall(const Instruction &I) {
        llvm::Triple tt(out_->getTargetTriple());
        std::vector<llvm::Value *> args;
        std::vector<llvm::Type *> argTys;
        for (auto *op : I.ops) {
            llvm::Value *v = val(op);
            if (v->getType()->isPointerTy()) v = b_.CreatePtrToInt(v, i64());
            else if (v->getType() != i64()) v = b_.CreateSExtOrTrunc(v, i64());
            args.push_back(v);
            argTys.push_back(i64());
        }
        std::string text, cons;
        if (tt.getArch() == llvm::Triple::x86_64) {
            static const char *regs[] = {"{rax}", "{rdi}", "{rsi}", "{rdx}", "{r10}", "{r8}", "{r9}"};
            text = "syscall";
            cons = "={rax}";
            for (size_t i = 0; i < args.size(); ++i) cons += std::string(",") + regs[i];
            cons += ",~{rcx},~{r11},~{memory}";
        } else if (tt.getArch() == llvm::Triple::aarch64) {
            static const char *regs[] = {"{x8}", "{x0}", "{x1}", "{x2}", "{x3}", "{x4}", "{x5}"};
            text = "svc #0";
            cons = "={x0}";
            for (size_t i = 0; i < args.size(); ++i) cons += std::string(",") + regs[i];
            cons += ",~{memory}";
        } else {
            // TODO: arm (32-bit): svc #0, r7 = number, r0-r5 arguments
            b_.CreateIntrinsic(llvm::Intrinsic::trap, {});
            return llvm::ConstantInt::get(i64(), -38); // -ENOSYS
        }
        auto *ia = llvm::InlineAsm::get(llvm::FunctionType::get(i64(), argTys, false), text, cons, true);
        return b_.CreateCall(ia, args, I.name);
    }

    // ------------------------------------------------------------ intrinsic
    llvm::Value *intrinsic(const Instruction &I) {
        auto op = [&](size_t i) { return val(I.ops[i]); };
        using ID = llvm::Intrinsic::ID;
        namespace In = llvm::Intrinsic;
        auto un = [&](ID id) { return b_.CreateUnaryIntrinsic(id, op(0), nullptr, I.name); };
        auto bin = [&](ID id) { return b_.CreateBinaryIntrinsic(id, op(0), op(1), nullptr, I.name); };
        auto withFalse = [&](ID id) {
            return b_.CreateIntrinsic(id, {op(0)->getType()}, {op(0), b_.getFalse()}, nullptr, I.name);
        };
        switch (I.intrin) {
        case Intrin::Memcpy: b_.CreateMemCpy(op(0), llvm::MaybeAlign(), op(1), llvm::MaybeAlign(), op(2)); return nullptr;
        case Intrin::Memmove: b_.CreateMemMove(op(0), llvm::MaybeAlign(), op(1), llvm::MaybeAlign(), op(2)); return nullptr;
        case Intrin::Memset: b_.CreateMemSet(op(0), op(1), op(2), llvm::MaybeAlign()); return nullptr;
        case Intrin::Sqrt: return un(In::sqrt);
        case Intrin::FAbs: return un(In::fabs);
        case Intrin::Floor: return un(In::floor);
        case Intrin::Ceil: return un(In::ceil);
        case Intrin::Round: return un(In::round);
        case Intrin::FTrunc: return un(In::trunc);
        case Intrin::Fma: return b_.CreateIntrinsic(In::fma, {op(0)->getType()}, {op(0), op(1), op(2)}, nullptr, I.name);
        case Intrin::FMin: return bin(In::minnum);
        case Intrin::FMax: return bin(In::maxnum);
        case Intrin::Abs: return withFalse(In::abs);
        case Intrin::SMin: return bin(In::smin);
        case Intrin::SMax: return bin(In::smax);
        case Intrin::UMin: return bin(In::umin);
        case Intrin::UMax: return bin(In::umax);
        case Intrin::Ctpop: return un(In::ctpop);
        case Intrin::Ctlz: return withFalse(In::ctlz);
        case Intrin::Cttz: return withFalse(In::cttz);
        case Intrin::Bswap: return un(In::bswap);
        case Intrin::SAddOv: return bin(In::sadd_with_overflow);
        case Intrin::UAddOv: return bin(In::uadd_with_overflow);
        case Intrin::SSubOv: return bin(In::ssub_with_overflow);
        case Intrin::USubOv: return bin(In::usub_with_overflow);
        case Intrin::SMulOv: return bin(In::smul_with_overflow);
        case Intrin::UMulOv: return bin(In::umul_with_overflow);
        case Intrin::Trap: b_.CreateIntrinsic(In::trap, {}); return nullptr;
        case Intrin::DebugTrap: b_.CreateIntrinsic(In::debugtrap, {}); return nullptr;
        case Intrin::Expect: return b_.CreateIntrinsic(In::expect, {op(0)->getType()}, {op(0), op(1)}, nullptr, I.name);
        case Intrin::Assume: b_.CreateAssumption(op(0)); return nullptr;
        case Intrin::Prefetch: {
            // ops: ptr, rw (0 read / 1 write), locality (0..3)
            auto *rw = b_.CreateSExtOrTrunc(op(1), b_.getInt32Ty());
            auto *loc = b_.CreateSExtOrTrunc(op(2), b_.getInt32Ty());
            b_.CreateIntrinsic(In::prefetch, {ptrTy()}, {op(0), rw, loc, b_.getInt32(1)});
            return nullptr;
        }
        case Intrin::ReadCycleCounter: return b_.CreateIntrinsic(In::readcyclecounter, {}, {}, nullptr, I.name);
        case Intrin::StackPointer: {
            // inline asm without side effects: the optimizer may hoist and share it (llvm.stacksave could not be)
            auto *asmType = llvm::FunctionType::get(ptrTy(), {}, false);
            auto *readSp = llvm::InlineAsm::get(asmType, "movq %rsp, $0", "=r", /*hasSideEffects=*/false);
            llvm::CallInst *call = b_.CreateCall(asmType, readSp, {}, I.name);
            call->setDoesNotAccessMemory(); // pure: LICM and GVN may move and merge it
            call->setDoesNotThrow();
            call->addFnAttr(llvm::Attribute::WillReturn);
            return call;
        }
        }
        return nullptr;
    }

    // ------------------------------------------------------------ instructions
    // TBAA: one root, one scalar type node per memory class (siblings never alias each other).
    // Accesses of the same class may alias; `Any` carries no tag and may alias everything.
    // docs/heavyir-lowering.md "Alias classes".
    void tagMemoryClass(llvm::Instruction *access, MemoryClass memoryClass) {
        if (memoryClass == MemoryClass::Any)
            return;
        llvm::MDBuilder md(ctx_);
        llvm::MDNode *root = md.createTBAARoot("saqut tbaa");
        // mutation 128: both classes share one type node, so they may alias again
        const char *name = memoryClass == MemoryClass::ArrayHeader || compilerMutation() == 128
                               ? "array.header"
                           : memoryClass == MemoryClass::IsolateRecord ? "isolate.record"
                           : memoryClass == MemoryClass::IsolateGlobal ? "isolate.global"
                                                                      : "array.element";
        llvm::MDNode *type = md.createTBAAScalarTypeNode(name, root);
        access->setMetadata(llvm::LLVMContext::MD_tbaa, md.createTBAAStructTagNode(type, type, 0));
    }

    llvm::Value *inst(const Instruction &I) {
        auto op = [&](size_t i) { return val(I.ops[i]); };
        const std::string &n = I.name;
        using BO = llvm::Instruction::BinaryOps;

        switch (I.op) {
        case Opcode::Add: return b_.CreateAdd(op(0), op(1), n);
        case Opcode::Sub: return b_.CreateSub(op(0), op(1), n);
        case Opcode::Mul: return b_.CreateMul(op(0), op(1), n);
        case Opcode::SDiv: return b_.CreateSDiv(op(0), op(1), n);
        case Opcode::UDiv: return b_.CreateUDiv(op(0), op(1), n);
        case Opcode::SRem: return b_.CreateSRem(op(0), op(1), n);
        case Opcode::URem: return b_.CreateURem(op(0), op(1), n);
        case Opcode::And: return b_.CreateAnd(op(0), op(1), n);
        case Opcode::Or: return b_.CreateOr(op(0), op(1), n);
        case Opcode::Xor: return b_.CreateXor(op(0), op(1), n);
        case Opcode::Shl: return b_.CreateShl(op(0), op(1), n);
        case Opcode::LShr: return b_.CreateLShr(op(0), op(1), n);
        case Opcode::AShr: return b_.CreateAShr(op(0), op(1), n);

        case Opcode::FAdd: return b_.CreateBinOp(BO::FAdd, op(0), op(1), n);
        case Opcode::FSub: return b_.CreateBinOp(BO::FSub, op(0), op(1), n);
        case Opcode::FMul: return b_.CreateBinOp(BO::FMul, op(0), op(1), n);
        case Opcode::FDiv: return b_.CreateBinOp(BO::FDiv, op(0), op(1), n);
        case Opcode::FRem: return b_.CreateBinOp(BO::FRem, op(0), op(1), n);
        case Opcode::FNeg: return b_.CreateFNeg(op(0), n);

        // ---- decimal: all inline, no runtime call
        case Opcode::DAdd: return b_.CreateAdd(op(0), op(1), n);
        case Opcode::DSub: return b_.CreateSub(op(0), op(1), n);
        case Opcode::DNeg: return b_.CreateNeg(op(0), n);
        case Opcode::DMul: {
            // (a * b) / 10^18  (i256 so the intermediate result does not overflow)
            auto *a = b_.CreateSExt(op(0), i256());
            auto *c = b_.CreateSExt(op(1), i256());
            auto *p = b_.CreateMul(a, c, "", false, true); // |p| < 2^254
            auto *q = sdivConst(p, llvm::APInt(256, (uint64_t)DEC_ONE), 255);
            return b_.CreateTrunc(q, ty(I.type), n);
        }
        case Opcode::DDiv: {
            // (a * 10^18) / b
            auto *a = b_.CreateMul(b_.CreateSExt(op(0), i256()), decOne(i256()), "", false, true);
            auto *q = b_.CreateSDiv(a, b_.CreateSExt(op(1), i256()));
            return b_.CreateTrunc(q, ty(I.type), n);
        }
        case Opcode::IntToDec: {
            auto *w = I.ops[0]->type->bits < 128 ? b_.CreateSExt(op(0), ty(I.type)) : op(0);
            return b_.CreateMul(w, decOne(ty(I.type)), n, false, true);
        }
        case Opcode::DecToInt: {
            auto *q = sdivConst(op(0), llvm::APInt(128, (uint64_t)DEC_ONE), 128);
            return I.type->bits < 128 ? b_.CreateTrunc(q, ty(I.type), n) : q;
        }

        case Opcode::ICmp: return b_.CreateICmp(pred(I.pred), op(0), op(1), n);
        case Opcode::FCmp: return b_.CreateFCmp(pred(I.pred), op(0), op(1), n);

        case Opcode::Trunc: return b_.CreateTrunc(op(0), ty(I.type), n);
        case Opcode::ZExt: return b_.CreateZExt(op(0), ty(I.type), n);
        case Opcode::SExt: return b_.CreateSExt(op(0), ty(I.type), n);
        case Opcode::FPTrunc: return b_.CreateFPTrunc(op(0), ty(I.type), n);
        case Opcode::FPExt: return b_.CreateFPExt(op(0), ty(I.type), n);
        case Opcode::FPToSI: return b_.CreateFPToSI(op(0), ty(I.type), n);
        case Opcode::FPToUI: return b_.CreateFPToUI(op(0), ty(I.type), n);
        case Opcode::SIToFP: return b_.CreateSIToFP(op(0), ty(I.type), n);
        case Opcode::UIToFP: return b_.CreateUIToFP(op(0), ty(I.type), n);
        case Opcode::PtrToInt: return b_.CreatePtrToInt(op(0), ty(I.type), n);
        case Opcode::IntToPtr: return b_.CreateIntToPtr(op(0), ty(I.type), n);
        case Opcode::Bitcast: return b_.CreateBitCast(op(0), ty(I.type), n);

        case Opcode::Alloca: {
            // allocas must always be in the entry block (required for mem2reg/SROA)
            auto *F = b_.GetInsertBlock()->getParent();
            llvm::IRBuilder<> eb(&F->getEntryBlock(), F->getEntryBlock().getFirstInsertionPt());
            return eb.CreateAlloca(ty(I.auxType), nullptr, n);
        }
        case Opcode::Load: {
            auto *L = b_.CreateLoad(ty(I.type), op(0), I.isVolatile, n);
            if (I.ordering != Ordering::NotAtomic) L->setAtomic(ordering(I.ordering));
            tagMemoryClass(L, I.memoryClass);
            return L;
        }
        case Opcode::Store: {
            auto *S = b_.CreateStore(op(0), op(1), I.isVolatile);
            if (I.ordering != Ordering::NotAtomic) S->setAtomic(ordering(I.ordering));
            tagMemoryClass(S, I.memoryClass);
            return nullptr;
        }
        case Opcode::GEP: {
            std::vector<llvm::Value *> idx;
            for (size_t i = 1; i < I.ops.size(); ++i) idx.push_back(op(i));
            return I.inBounds ? b_.CreateInBoundsGEP(ty(I.auxType), op(0), idx, n)
                              : b_.CreateGEP(ty(I.auxType), op(0), idx, n);
        }

        case Opcode::AtomicRMW:
            return b_.CreateAtomicRMW(rmwOp(I.rmw), op(0), op(1), llvm::MaybeAlign(), ordering(I.ordering));
        case Opcode::CmpXchg:
            return b_.CreateAtomicCmpXchg(op(0), op(1), op(2), llvm::MaybeAlign(), ordering(I.ordering),
                                          failureOrdering(I.ordering));
        case Opcode::Fence: b_.CreateFence(ordering(I.ordering)); return nullptr;

        case Opcode::ExtractValue: return b_.CreateExtractValue(op(0), I.indices, n);
        case Opcode::InsertValue: return b_.CreateInsertValue(op(0), op(1), I.indices, n);

        case Opcode::Call: {
            std::vector<llvm::Value *> args;
            for (size_t i = 0; i < I.ops.size(); ++i) args.push_back(op(i));
            auto *F = funcs_.at(I.callee);
            auto *C = b_.CreateCall(F, args, I.type->isVoid() ? "" : n);
            C->setCallingConv(F->getCallingConv()); // a mismatch = UB
            if (I.tail && !gcFrame_) C->setTailCall();
            return C;
        }
        case Opcode::CallIndirect: {
            std::vector<llvm::Value *> args;
            for (size_t i = 1; i < I.ops.size(); ++i) args.push_back(op(i));
            auto *C = b_.CreateCall(fnTy(I.auxType), op(0), args, I.type->isVoid() ? "" : n);
            if (I.tail && !gcFrame_) C->setTailCall();
            return C;
        }
        case Opcode::Intrinsic: return intrinsic(I);
        case Opcode::InlineAsm: {
            std::vector<llvm::Value *> args;
            std::vector<llvm::Type *> tys;
            for (size_t i = 0; i < I.ops.size(); ++i) {
                args.push_back(op(i));
                tys.push_back(args.back()->getType());
            }
            auto *ia = llvm::InlineAsm::get(llvm::FunctionType::get(ty(I.type), tys, false), I.asmText,
                                            I.asmConstraints, I.asmSideEffect);
            return b_.CreateCall(ia, args, I.type->isVoid() ? "" : n);
        }
        case Opcode::Syscall: return syscall(I);

        case Opcode::GcRootStore: b_.CreateStore(op(0), gcSlotPtr(I.slot)); return nullptr;
        case Opcode::GcRootLoad: return b_.CreateLoad(ptrTy(), gcSlotPtr(I.slot), n);

        case Opcode::DbgDeclare: {
            if (!dib_) return nullptr;
            auto *var = dib_->createAutoVariable(curSP_, I.name, diFileFor(I.loc.file),
                                                 I.loc.valid() ? I.loc.line : curFn_->loc.line, diTy(I.auxType), true);
            dib_->insertDeclare(op(0), var, dib_->createExpression(), b_.getCurrentDebugLocation().get(),
                                b_.GetInsertBlock());
            return nullptr;
        }

        case Opcode::Select: return b_.CreateSelect(op(0), op(1), op(2), n);
        case Opcode::Copy: return op(0); // $x = copy T v  -> just a store (define() does it)

        case Opcode::Ret:
            if (gcFrame_) emitGcEpilogue();
            if (I.ops.empty()) b_.CreateRetVoid();
            else b_.CreateRet(op(0));
            return nullptr;
        case Opcode::Br: b_.CreateBr(blocks_.at(I.blocks[0])); return nullptr;
        case Opcode::CondBr: {
            llvm::MDNode *w = nullptr;
            llvm::MDBuilder md(ctx_);
            if (I.hint == BranchHint::Likely) w = md.createBranchWeights(2000, 1);
            if (I.hint == BranchHint::Unlikely) w = md.createBranchWeights(1, 2000);
            b_.CreateCondBr(op(0), blocks_.at(I.blocks[0]), blocks_.at(I.blocks[1]), w);
            return nullptr;
        }
        case Opcode::Switch: {
            auto *S = b_.CreateSwitch(op(0), blocks_.at(I.blocks[0]), I.ops.size() - 1);
            for (size_t i = 1; i < I.ops.size(); ++i)
                S->addCase(llvm::cast<llvm::ConstantInt>(op(i)), blocks_.at(I.blocks[i]));
            return nullptr;
        }
        case Opcode::Unreachable: b_.CreateUnreachable(); return nullptr;
        }
        return nullptr;
    }
};

} // namespace

std::unique_ptr<llvm::Module> lowerToLLVM(const lir::Module &m, llvm::LLVMContext &ctx, const TargetAttrs &target) {
    return Lowerer(m, ctx, target).run();
}

} // namespace saqut::backend
