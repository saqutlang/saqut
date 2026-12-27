// ForeignEmitter: the values of `handle` types. A value is a struct whose one field numbers the
// handle (runtime/foreign_handles.h), so it is counted, copied and moved like any struct.
#include "compiler/emit/ForeignEmitter.h"

#include "compiler/emit/CountingEmitter.h"

#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

void ForeignEmitter::emitHandleHelpers() {
    for (const StructInfo *handle : program_.externHandles) {
        if (handle->closer != nullptr && !isLeftOut(*handle))
            emitCloserThunk(*handle);
        else
            closers_.push_back(nullptr);
        emitMaker(*handle);
    }
}

// A handle of a std block that the program does not use (CheckStandard.cpp): no closer of it is
// built.
bool ForeignEmitter::isLeftOut(const StructInfo &handle) const {
    for (const TypedProgram::ExternLibrary &library : program_.externLibraries)
        if (!library.used && !library.functions.empty() &&
            library.functions.front()->module == handle.module)
            return true;
    return false;
}

// `void thunk(i64 id)`: what the runtime calls when the owner of the handle dies of a panic.
void ForeignEmitter::emitCloserThunk(const StructInfo &handle) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *handleT = types_.hirType(Ty::structOf(const_cast<StructInfo *>(&handle)));
    hir::Function *thunk =
        builder_.declareFunction("sqt.extern.close." + std::to_string(handle.handleType),
                                 builder_.voidType(), {longT}, {"id"});
    builder_.setFunctionDebugName(thunk, handle.closer->name);
    context_.state = {};
    builder_.beginFunction(thunk);
    builder_.clearCurrentLocation();
    hir::Value *value = builder_.objNew(handleT, {{0, thunk->params[0].get()}});
    builder_.call(functions_.functionOf(handle.closer), {value});
    builder_.release(handleT, value);
    builder_.retVoid();
    builder_.endFunction();
    closers_.push_back(thunk);
}

// `i64 make(i64 id)`: a new struct for a number of the runtime, as reference bits; 0 for the 0 that
// stands for NULL.
void ForeignEmitter::emitMaker(const StructInfo &handle) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *handleT = types_.hirType(Ty::structOf(const_cast<StructInfo *>(&handle)));
    hir::Function *maker = builder_.declareFunction(
        "sqt.extern.handle." + std::to_string(handle.handleType), longT, {longT}, {"id"});
    context_.state = {};
    builder_.beginFunction(maker);
    builder_.clearCurrentLocation();
    hir::Value *id = maker->params[0].get();
    hir::Block *none = builder_.declareBlock("none");
    hir::Block *some = builder_.declareBlock("some");
    builder_.condBr(builder_.compare(hir::Op::Eq, longT, id, builder_.constSigned(longT, 0)), none,
                    some);
    builder_.placeBlock(none);
    builder_.setInsertionBlock(none);
    builder_.ret(builder_.constSigned(longT, 0));
    builder_.placeBlock(some);
    builder_.setInsertionBlock(some);
    hir::Value *value = builder_.objNew(handleT, {{0, id}});
    hir::Value *bits = builder_.refBits(handleT, value);
    builder_.callRuntime(builder_.voidType(), "rt_foreign_handle_own", {bits});
    builder_.ret(bits);
    builder_.endFunction();
    makers_.push_back(maker);
}

Val ForeignEmitter::makeHandle(int32_t type, hir::Value *pointer, Ty resultType, int flags,
                               std::vector<Required> *required) {
    // nothing can end a handle of such a type: it is C's, as a `borrowed` one is
    const StructInfo &info = *program_.externHandles[type];
    // mutation 1129: it is kept in the table
    if (info.closer == nullptr && !info.closedByFunction && compilerMutation() != 1129)
        flags |= rt::kHandleBorrowed;
    hir::Value *id = builder_.callRuntime(types_.hirType(Ty::Long), "rt_foreign_handle_result",
                                          {pointer, number(type), number(flags)});
    if (required != nullptr)
        required->push_back({id, false, flags});
    hir::Value *bits = builder_.call(makers_[type], {id});
    return {builder_.bitsRef(types_.hirType(resultType), bits), Own::Owned, resultType};
}

// The handle is no longer anyone's from the start of its closer: a panic inside does not run it
// again. A second `close()` does nothing. The value is read in more than one block, so it is
// carried in a variable; the variable has no count of its own, the caller's reference is released
// through it.
void ForeignEmitter::emitClose(const frontend::SyntaxNode &node, const Val &handle) {
    Ty concrete = context_.concrete(handle.type);
    const StructInfo &info = *concrete.structInfo();
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *handleT = types_.hirType(concrete);
    hir::Value *value = handle.value;
    if (isBoxed(concrete))
        value = builder_.optSome(handleT, value);
    hir::Var *held = counting_.aliasOf(slotTypeOf(concrete), value, "closing");
    auto read = [&]() -> hir::Value * {
        return isBoxed(concrete) ? static_cast<hir::Value *>(builder_.optUnwrap(handleT, held))
                                 : held;
    };
    const frontend::SourceFile &file = context_.fileOf(node);
    frontend::LineColumn position = file.lineColumn(node.span.begin);
    hir::Value *open =
        builder_.callRuntime(longT, "rt_foreign_closing",
                             {builder_.refBits(handleT, read()), builder_.stringConst(file.name()),
                              number(static_cast<int64_t>(position.line)),
                              number(static_cast<int64_t>(position.column))});
    hir::Block *close = builder_.declareBlock(context_.uniqueName("close"));
    hir::Block *closed = builder_.declareBlock(context_.uniqueName("closed"));
    builder_.condBr(builder_.compare(hir::Op::Ne, longT, open, builder_.constSigned(longT, 0)),
                    close, closed);
    builder_.placeBlock(close);
    builder_.setInsertionBlock(close);
    builder_.call(functions_.functionOf(info.closer), {read()});
    builder_.callRuntime(builder_.voidType(), "rt_foreign_closed",
                         {builder_.refBits(handleT, read())});
    builder_.br(closed);
    builder_.placeBlock(closed);
    builder_.setInsertionBlock(closed);
    if (handle.own == Own::Owned)
        counting_.releaseValue({read(), Own::Owned, concrete});
}

} // namespace saqut::compiler::emit
