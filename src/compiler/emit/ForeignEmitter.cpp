// ForeignEmitter: see ForeignEmitter.h.
#include "compiler/emit/ForeignEmitter.h"

#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::SyntaxNode;
using rt::ForeignKind;

hir::Instruction *ForeignEmitter::runtime(hir::Type *result, const std::string &symbol,
                                          const std::vector<hir::Value *> &arguments) {
    return builder_.callRuntime(result, symbol, arguments);
}

hir::Value *ForeignEmitter::number(int64_t value) {
    return builder_.constSigned(types_.hirType(Ty::Int), value);
}

void ForeignEmitter::emitLoader() {
    emitHandleHelpers(); // a block may declare handles and no function
    if (program_.externLibraries.empty())
        return;
    loader_ = builder_.declareFunction("sqt.load_libraries", builder_.voidType(), {});
    context_.state = {};
    builder_.beginFunction(loader_);
    builder_.clearCurrentLocation();
    hir::Type *longT = types_.hirType(Ty::Long);
    for (size_t type = 0; type < closers_.size(); ++type)
        if (closers_[type] != nullptr)
            runtime(
                builder_.voidType(), "rt_foreign_handle_type",
                {number(static_cast<int64_t>(type)), builder_.functionReference(closers_[type])});
    for (const TypedProgram::ExternLibrary &library : program_.externLibraries) {
        std::string names;
        for (const std::string &name : library.names)
            names += (names.empty() ? "" : "\n") + name;
        runtime(builder_.voidType(), "rt_foreign_library",
                {builder_.stringConst(names), builder_.stringConst(library.location)});
        for (const FunctionInfo *function : library.functions)
            runtime(builder_.voidType(), "rt_foreign_symbol",
                    {builder_.stringConst(function->externName)});
        runtime(builder_.voidType(), "rt_foreign_open", {});
        for (size_t i = 0; i < library.functions.size(); ++i) {
            const FunctionInfo *function = library.functions[i];
            std::string symbol = "sqt.extern." + function->module->symbolPrefix() + function->name;
            hir::GlobalVariable *global = builder_.declareGlobal(symbol, longT);
            pointers_[function] = global;
            builder_.globalStore(
                global, runtime(longT, "rt_foreign_address", {number(static_cast<int64_t>(i))}));
        }
    }
    runtime(builder_.voidType(), "rt_foreign_loaded", {});
    builder_.retVoid();
    builder_.endFunction();
}

// A number or bool as the 64-bit word the runtime takes.
hir::Value *ForeignEmitter::word(const Val &value) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *from = types_.hirType(value.type);
    if (value.type == Ty::Long)
        return value.value;
    if (value.type == Ty::Bool)
        return builder_.conv(from, value.value, longT);
    return builder_.convWrap(from, value.value, longT);
}

void ForeignEmitter::handOver(int index, const ForeignSignature::Parameter &parameter,
                              const Val &value) {
    hir::Value *position = number(index);
    hir::Value *kind = number(static_cast<int64_t>(parameter.kind));
    bool real = parameter.kind == ForeignKind::Float32 || parameter.kind == ForeignKind::Float64;
    if (parameter.out) {
        runtime(builder_.voidType(), real ? "rt_foreign_out_real" : "rt_foreign_out",
                {position, real ? value.value : word(value), kind});
    } else if (parameter.kind == ForeignKind::Handle ||
               parameter.kind == ForeignKind::OptionalHandle) {
        hir::Value *bits = builder_.refBits(types_.hirType(value.type), value.value);
        runtime(builder_.voidType(), "rt_foreign_handle",
                {position, bits, number(parameter.closes ? 1 : 0)});
    } else if (parameter.kind == ForeignKind::String ||
               parameter.kind == ForeignKind::OptionalString ||
               parameter.kind == ForeignKind::Array) {
        hir::Value *bits = builder_.refBits(types_.hirType(value.type), value.value);
        runtime(builder_.voidType(), "rt_foreign_reference", {position, bits, kind});
    } else {
        runtime(builder_.voidType(), real ? "rt_foreign_real" : "rt_foreign_word",
                {position, real ? value.value : word(value), kind});
    }
}

Val ForeignEmitter::fromWord(hir::Value *bits, Ty type) {
    hir::Type *longT = types_.hirType(Ty::Long);
    if (type == Ty::Long)
        return {bits, Own::Plain, type};
    if (type == Ty::Bool)
        return {builder_.compare(hir::Op::Ne, longT, bits, builder_.constSigned(longT, 0)),
                Own::Plain, type};
    return {builder_.convWrap(longT, bits, types_.hirType(type)), Own::Plain, type};
}

Val ForeignEmitter::call(const FunctionInfo &target, size_t count) {
    ForeignKind result = target.external->result;
    hir::Type *longT = types_.hirType(Ty::Long);
    std::vector<hir::Value *> operands{builder_.globalLoad(pointers_.at(&target)),
                                       number(static_cast<int64_t>(count)),
                                       number(static_cast<int64_t>(result))};
    if (result == ForeignKind::Float32 || result == ForeignKind::Float64)
        return {runtime(types_.hirType(Ty::Double), "rt_foreign_call_real", operands), Own::Plain,
                target.returnType};
    if (result == ForeignKind::String || result == ForeignKind::OptionalString) {
        hir::Value *bits = runtime(longT, "rt_foreign_call_string", operands);
        return {builder_.bitsRef(types_.hirType(target.returnType), bits), Own::Owned,
                target.returnType};
    }
    hir::Instruction *word = runtime(longT, "rt_foreign_call", operands);
    if (result == ForeignKind::Handle || result == ForeignKind::OptionalHandle)
        return makeHandle(target.external->resultHandle, word,
                          result == ForeignKind::OptionalHandle, target.returnType);
    if (result == ForeignKind::Void)
        return {nullptr, Own::Plain, Ty::Void};
    return fromWord(word, target.returnType);
}

// What C wrote goes into the variable the way an assignment would (StatementEmitter).
void ForeignEmitter::writeBack(int index, const ForeignSignature::Parameter &parameter,
                               const SyntaxNode &argument) {
    const Binding *binding = scopes_.findBinding(std::string(argument.children[0]->text));
    std::vector<hir::Value *> operands{number(index), number(static_cast<int64_t>(parameter.kind))};
    bool real = parameter.kind == ForeignKind::Float32 || parameter.kind == ForeignKind::Float64;
    Val value = real ? Val{runtime(types_.hirType(Ty::Double), "rt_foreign_written_real", operands),
                           Own::Plain, binding->type}
                     : fromWord(runtime(types_.hirType(Ty::Long), "rt_foreign_written", operands),
                                binding->type);
    if (compilerMutation() == 1071) // mutation 1071: what C wrote is dropped
        return;
    if (binding->cell)
        cells_.storeIntoCell(*binding, value);
    else if (binding->capture >= 0)
        lambdas_.storeIntoCapture(*binding, value);
    else
        locals_.storeIntoVariable(static_cast<hir::Var *>(binding->value), value, false);
}

Val ForeignEmitter::emitCall(const SyntaxNode &node, const FunctionInfo &target,
                             const std::vector<const SyntaxNode *> &argumentNodes,
                             const std::vector<Val> &arguments) {
    const ForeignSignature &signature = *target.external;
    const frontend::SourceFile &file = context_.fileOf(node);
    frontend::LineColumn position = file.lineColumn(node.span.begin);
    runtime(builder_.voidType(), "rt_foreign_site",
            {builder_.stringConst(file.name()), number(static_cast<int64_t>(position.line)),
             number(static_cast<int64_t>(position.column)),
             builder_.stringConst(target.externName)});
    for (size_t i = 0; i < arguments.size(); ++i)
        handOver(static_cast<int>(i), signature.parameters[i], arguments[i]);
    Val result = call(target, arguments.size());
    for (size_t i = 0; i < arguments.size(); ++i)
        if (signature.parameters[i].out)
            writeBack(static_cast<int>(i), signature.parameters[i], *argumentNodes[i]);
    return result;
}

} // namespace saqut::compiler::emit
