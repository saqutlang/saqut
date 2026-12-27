// ForeignEmitter: see ForeignEmitter.h.
#include "compiler/emit/ForeignEmitter.h"

#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/ErrorEmitter.h"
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

void ForeignEmitter::declarePointers(const TypedProgram::ExternLibrary &library) {
    for (const FunctionInfo *function : library.functions) {
        std::string symbol = "sqt.extern." + function->module->symbolPrefix() + function->name;
        pointers_[function] = builder_.declareGlobal(symbol, types_.hirType(Ty::Long));
        if (!function->external->frees.empty())
            frees_[function] = builder_.declareGlobal(symbol + ".frees", types_.hirType(Ty::Long));
    }
}

void ForeignEmitter::emitBlockSymbols(const TypedProgram::ExternLibrary &library) {
    std::string names;
    for (const std::string &name : library.names)
        names += (names.empty() ? "" : "\n") + name;
    runtime(builder_.voidType(), "rt_foreign_library",
            {builder_.stringConst(names), builder_.stringConst(library.location)});
    for (const FunctionInfo *function : library.functions) {
        runtime(builder_.voidType(), "rt_foreign_symbol",
                {builder_.stringConst(function->externName)});
        if (!function->external->frees.empty())
            runtime(builder_.voidType(), "rt_foreign_symbol",
                    {builder_.stringConst(function->external->frees)});
    }
}

// The candidates of a block that is not `optional` are tried and its pointers stored.
void ForeignEmitter::emitBlockOpening(const TypedProgram::ExternLibrary &library) {
    emitBlockSymbols(library);
    runtime(builder_.voidType(), "rt_foreign_open", {});
    // in the order of the symbols
    int64_t index = 0;
    auto store = [&](hir::GlobalVariable *global) {
        builder_.globalStore(
            global, runtime(types_.hirType(Ty::Long), "rt_foreign_address", {number(index++)}));
    };
    for (const FunctionInfo *function : library.functions) {
        store(pointers_.at(function));
        if (!function->external->frees.empty())
            store(frees_.at(function));
    }
}

hir::Value *ForeignEmitter::addressOf(const FunctionInfo &function, bool frees) {
    if (auto found = optional_.find(&function); found != optional_.end())
        return runtime(types_.hirType(Ty::Long), "rt_foreign_optional_address",
                       {number(found->second.block),
                        number(frees ? found->second.frees : found->second.symbol)});
    return builder_.globalLoad(frees ? frees_.at(&function) : pointers_.at(&function));
}

// `i64 load()`: opens an `extern optional` block; 0 when it cannot be.
hir::Function *ForeignEmitter::emitOptionalLoader(size_t index) {
    hir::Function *loader = builder_.declareFunction("sqt.extern.load." + std::to_string(index),
                                                     types_.hirType(Ty::Long), {});
    context_.state = {};
    builder_.beginFunction(loader);
    builder_.clearCurrentLocation();
    runtime(builder_.voidType(), "rt_foreign_begin_optional", {});
    emitBlockSymbols(program_.externLibraries[index]);
    runtime(builder_.voidType(), "rt_foreign_open_optional", {number(static_cast<int64_t>(index))});
    builder_.ret(runtime(types_.hirType(Ty::Long), "rt_foreign_opened", {}));
    builder_.endFunction();
    return loader;
}

void ForeignEmitter::emitLoader() {
    emitHandleHelpers(); // a block may declare handles and no function
    // a program with an `extern` block starts by keeping `main` where it is (K-172); not for an
    // `optional` block of std/*.sqt, whose libraries (OpenSSL) need no particular thread, and not
    // at all for one that the program does not use
    bool startup = false;
    bool reserveMain = false;
    for (size_t i = 0; i < program_.externLibraries.size(); ++i) {
        const TypedProgram::ExternLibrary &library = program_.externLibraries[i];
        if (!library.used)
            continue;
        startup = true;
        reserveMain = reserveMain || !library.standard || !library.optional;
        if (!library.optional) {
            declarePointers(library);
            continue;
        }
        int32_t symbol = 0;
        for (const FunctionInfo *function : library.functions) {
            Optional &place = optional_[function];
            place = {static_cast<int32_t>(i), symbol++};
            if (!function->external->frees.empty())
                place.frees = symbol++;
        }
        optionalLoaders_[i] = emitOptionalLoader(i);
    }
    // a user's block of handles only still keeps `main`
    for (const StructInfo *handle : program_.externHandles)
        if (!handle->module->isStandard)
            startup = reserveMain = true;
    if (!startup)
        return;
    loader_ = builder_.declareFunction("sqt.load_libraries", builder_.voidType(), {});
    context_.state = {};
    builder_.beginFunction(loader_);
    builder_.clearCurrentLocation();
    if (reserveMain)
        runtime(builder_.voidType(), "rt_foreign_reserve_main", {});
    if (!optionalLoaders_.empty())
        runtime(builder_.voidType(), "rt_foreign_optional_blocks",
                {number(static_cast<int64_t>(program_.externLibraries.size()))});
    for (size_t type = 0; type < closers_.size(); ++type)
        if (closers_[type] != nullptr)
            runtime(
                builder_.voidType(), "rt_foreign_handle_type",
                {number(static_cast<int64_t>(type)), builder_.functionReference(closers_[type])});
    for (const TypedProgram::ExternLibrary &library : program_.externLibraries)
        if (!library.optional && library.used)
            emitBlockOpening(library);
    runtime(builder_.voidType(), "rt_foreign_loaded", {});
    builder_.retVoid();
    builder_.endFunction();
}

Val ForeignEmitter::emitLoad(const SyntaxNode &node) {
    Ty type = Ty::resultOf(Ty::Void);
    size_t library = program_.externLoads.at(node.children[0]);
    hir::Function *result =
        builder_.declareFunction("sqt.extern.load_result." + std::to_string(loadResults_.size()),
                                 types_.hirType(type), {types_.hirType(Ty::Long)}, {"ok"});
    loadResults_.push_back({result, &node});
    hir::Value *ok = builder_.call(optionalLoaders_.at(library), {});
    return {builder_.call(result, {ok}), Own::Owned, type};
}

// `Result<void> result(i64 ok)` for every `load()` call: its Error names the place of the call.
void ForeignEmitter::emitLoadResults() {
    Ty type = Ty::resultOf(Ty::Void);
    for (auto &[function, node] : loadResults_) {
        hir::Type *longT = types_.hirType(Ty::Long);
        context_.state = {};
        builder_.beginFunction(function);
        builder_.clearCurrentLocation();
        hir::Block *loaded = builder_.declareBlock("loaded");
        hir::Block *missing = builder_.declareBlock("missing");
        builder_.condBr(builder_.compare(hir::Op::Ne, longT, function->params[0].get(),
                                         builder_.constSigned(longT, 0)),
                        loaded, missing);
        builder_.placeBlock(loaded);
        builder_.setInsertionBlock(loaded);
        builder_.ret(types_.zeroValue(type)); // the zero struct is success
        builder_.placeBlock(missing);
        builder_.setInsertionBlock(missing);
        hir::Value *message = runtime(types_.hirType(Ty::String), "rt_foreign_failure", {});
        Val error = errors_.newError(*node, message, rt::ErrorKind::NotFound);
        builder_.ret(conversions_.resultFailure(type, error).value);
        builder_.endFunction();
    }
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
    bool handle =
        parameter.kind == ForeignKind::Handle || parameter.kind == ForeignKind::OptionalHandle;
    if (parameter.out && handle) { // C is given NULL; the variable's old handle stays open
        runtime(builder_.voidType(), "rt_foreign_out",
                {position, builder_.constSigned(types_.hirType(Ty::Long), 0), kind});
    } else if (parameter.kind == ForeignKind::Struct ||
               parameter.kind == ForeignKind::OptionalStruct) {
        handOverStruct(index, parameter, value);
    } else if (parameter.out) {
        runtime(builder_.voidType(), real ? "rt_foreign_out_real" : "rt_foreign_out",
                {position, real ? value.value : word(value), kind});
    } else if (handle) {
        hir::Value *bits = builder_.refBits(types_.hirType(value.type), value.value);
        runtime(builder_.voidType(), "rt_foreign_handle",
                {position, bits, number(parameter.closes ? 1 : 0)});
    } else if (parameter.kind == ForeignKind::String ||
               parameter.kind == ForeignKind::OptionalString ||
               parameter.kind == ForeignKind::Array ||
               parameter.kind == ForeignKind::OptionalArray) {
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

Val ForeignEmitter::call(const FunctionInfo &target, size_t count,
                         std::vector<Required> &required) {
    ForeignKind result = target.external->result;
    hir::Type *longT = types_.hirType(Ty::Long);
    std::vector<hir::Value *> operands{addressOf(target, false),
                                       number(static_cast<int64_t>(count)),
                                       number(static_cast<int64_t>(result))};
    if (result == ForeignKind::Float32 || result == ForeignKind::Float64)
        return {runtime(types_.hirType(Ty::Double), "rt_foreign_call_real", operands), Own::Plain,
                target.returnType};
    if (result == ForeignKind::String || result == ForeignKind::OptionalString) {
        if (!target.external->frees.empty())
            runtime(builder_.voidType(), "rt_foreign_frees", {addressOf(target, true)});
        hir::Value *bits = runtime(longT, "rt_foreign_call_string", {operands[0], operands[1]});
        if (result == ForeignKind::String)
            required.push_back({bits, true, 0});
        return {builder_.bitsRef(types_.hirType(target.returnType), bits), Own::Owned,
                target.returnType};
    }
    if (result == ForeignKind::Struct || result == ForeignKind::OptionalStruct) {
        bool frees = !target.external->frees.empty();
        if (frees)
            runtime(builder_.voidType(), "rt_foreign_frees", {addressOf(target, true)});
        hir::Value *address = runtime(longT, "rt_foreign_call", operands);
        // read before any saQut code can run: C may give the same memory to another thread
        Val value = structAt(address, target.returnType, required);
        if (result == ForeignKind::Struct)
            required.push_back({address, false, 0});
        if (frees)
            runtime(builder_.voidType(), "rt_foreign_release", {address});
        return value;
    }
    hir::Instruction *word = runtime(longT, "rt_foreign_call", operands);
    if (result == ForeignKind::Handle || result == ForeignKind::OptionalHandle)
        return makeHandle(target.external->resultHandle, word, target.returnType,
                          target.external->borrowedResult ? rt::kHandleBorrowed : 0,
                          result == ForeignKind::Handle ? &required : nullptr);
    if (result == ForeignKind::Void)
        return {nullptr, Own::Plain, Ty::Void};
    return fromWord(word, target.returnType);
}

Val ForeignEmitter::written(int index, const ForeignSignature::Parameter &parameter,
                            const Binding &binding, std::vector<Required> &required) {
    std::vector<hir::Value *> operands{number(index), number(static_cast<int64_t>(parameter.kind))};
    bool real = parameter.kind == ForeignKind::Float32 || parameter.kind == ForeignKind::Float64;
    bool handle =
        parameter.kind == ForeignKind::Handle || parameter.kind == ForeignKind::OptionalHandle;
    if (real)
        return {runtime(types_.hirType(Ty::Double), "rt_foreign_written_real", operands),
                Own::Plain, binding.type};
    hir::Value *word = runtime(types_.hirType(Ty::Long), "rt_foreign_written", operands);
    if (parameter.kind == ForeignKind::Struct || parameter.kind == ForeignKind::OptionalStruct) {
        hir::Value *address =
            runtime(types_.hirType(Ty::Long), "rt_foreign_written",
                    {operands[0], number(static_cast<int64_t>(ForeignKind::Uint64))});
        return structAt(address, context_.concrete(binding.type), required);
    }
    if (handle) // the ownership starts here, as with a returned handle
        return makeHandle(parameter.handleType, word, context_.concrete(binding.type),
                          rt::kHandleWritten,
                          parameter.kind == ForeignKind::Handle ? &required : nullptr);
    return fromWord(word, binding.type);
}

// What C wrote goes into the variable the way an assignment would (StatementEmitter).
void ForeignEmitter::store(const Binding &binding, const Val &value) {
    if (compilerMutation() == 1071) // mutation 1071: what C wrote is dropped
        return;
    if (binding.cell)
        cells_.storeIntoCell(binding, value);
    else if (binding.capture >= 0)
        lambdas_.storeIntoCapture(binding, value);
    else
        locals_.storeIntoVariable(static_cast<hir::Var *>(binding.value), value, false);
}

void ForeignEmitter::require(const std::vector<Required> &required) {
    for (const Required &what : required)
        if (what.text && !what.field.empty())
            runtime(builder_.voidType(), "rt_foreign_require_field",
                    {what.value, builder_.stringConst(what.field)});
        else if (what.text)
            runtime(builder_.voidType(), "rt_foreign_require_text", {what.value});
        else
            runtime(builder_.voidType(), "rt_foreign_require_handle",
                    {what.value, number(what.flags)});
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
    std::vector<Required> required;
    Val result = call(target, arguments.size(), required);
    // mutation 1094: the result is looked at before the `out` handles are taken
    if (compilerMutation() == 1094)
        require(required);
    std::vector<std::pair<const Binding *, Val>> writes;
    for (size_t i = 0; i < arguments.size(); ++i) {
        if (!signature.parameters[i].out)
            continue;
        const Binding *binding =
            scopes_.findBinding(std::string(argumentNodes[i]->children[0]->text));
        writes.push_back(
            {binding, written(static_cast<int>(i), signature.parameters[i], *binding, required)});
    }
    if (compilerMutation() != 1094)
        require(required);
    for (const auto &[binding, value] : writes)
        store(*binding, value);
    return result;
}

} // namespace saqut::compiler::emit
