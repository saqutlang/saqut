// HIR generation: module level (issue #312). Types, function declarations, the `main` wrapper and
// the per-function frame. Expressions, statements and RC helpers are in the HirEmitter*.cpp files.
#include "compiler/HirEmitter.h"

#include "support/CompilerMutation.h"
#include <functional>

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

HirEmitter::HirEmitter(const TypedProgram &program, hir::Module &module)
    : program_(program), module_(module), builder_(module) {
    for (const auto &scope : program.modules)
        files_[scope->file->id()] = {scope->file, builder_.addFile(scope->file->name())};
}

const frontend::SourceFile &HirEmitter::fileOf(const SyntaxNode &node) const {
    if (compilerMutation() == 69) // mutation 69: a panic names the entry file
        return *program_.modules[0]->file;
    return *files_.at(node.span.file).file;
}

hir::Type *HirEmitter::hirType(Ty type) {
    type = concrete(type); // inside a generic body `T` is the current type argument
    switch (type.kind()) {
    case TyKind::Bool:
        return builder_.boolType();
    case TyKind::Byte:
        return builder_.intType(8, false);
    case TyKind::Int:
    case TyKind::Enum: // DECISIONS.md L-7.8: an enum is an int at run time
        return builder_.intType(32, true);
    case TyKind::Uint:
        return builder_.intType(32, false);
    case TyKind::Long:
        return builder_.intType(64, true);
    case TyKind::Ulong:
        return builder_.intType(64, false);
    case TyKind::Double:
        return builder_.floatType(64);
    case TyKind::String:
        return builder_.stringType();
    case TyKind::Array:
        return builder_.arrayType(hirType(type.element()));
    case TyKind::Optional:
        if (!isNativeOptional(type))
            return optionalStruct(type)->type;
        return builder_.optType(hirType(type.element()));
    case TyKind::Struct:
        if (isInterface(type)) // any object that carries the interface's table
            return builder_.anyObjectType(methodTable(*type.structInfo()));
        return structDefinition(type)->type;
    case TyKind::Result:
        return resultStruct(type)->type;
    case TyKind::Weak: // the field-less obj that stands for the runtime's weak box
        return builder_.weakBoxType(hirType(type.element()));
    case TyKind::Function: { // a lambda value: function + environment (DECISIONS.md L-5.8)
        std::vector<hir::Type *> parameters;
        for (Ty parameter : type.parameters())
            parameters.push_back(hirType(parameter));
        return builder_.boundType(hirType(type.element()), parameters);
    }
    default:
        return builder_.voidType();
    }
}

// A user struct is an RC `obj` (a reference type, #315). Declared on first use; the fields are
// added right after, so a field may refer back to the struct itself through opt.
// A generic one gets one definition per set of type arguments (`Pair<int, string>`).
hir::TypeDef *HirEmitter::structDefinition(Ty type) {
    auto found = structDefinitions_.find(type);
    if (found != structDefinitions_.end())
        return found->second;
    StructInfo *info = type.structInfo();
    std::string prefix = info->module == nullptr ? "" : info->module->symbolPrefix();
    std::string symbol = "sqt." + prefix + info->name;
    if (!type.parameters().empty())
        symbol += ".of." + std::to_string(++counter_);
    hir::TypeDef *definition = builder_.declareObject(symbol);
    if (isHandleTy(type))
        builder_.setAtomicRc(definition);
    builder_.setTypeDebugName(definition, tyName(type));
    builder_.setTypeDebugKind(definition, info->classInfo != nullptr ? "class" : "struct");
    structDefinitions_[type] = definition;
    if (info->classInfo != nullptr && info->classInfo->base != nullptr) // its fields come first
        builder_.setPrefix(definition, structDefinition(Ty::structOf(info->classInfo->base)));
    for (size_t i = 0; i < info->fields.size(); ++i)
        builder_.addField(definition, info->fields[i].name, hirType(fieldType(type, i)));
    return definition;
}

Ty HirEmitter::fieldType(Ty owner, size_t index) const {
    return substitute(owner.structInfo()->fields[index].type, bindingsOf(owner));
}

HirEmitter::InstanceKey HirEmitter::instanceKey(const void *owner, const std::vector<Ty> &types) {
    std::vector<const void *> data;
    for (Ty type : types)
        data.push_back(type.data());
    return {owner, data};
}

// One copy of a generic function per set of (concrete) type arguments.
hir::Function *HirEmitter::functionInstance(FunctionInfo &info, const std::vector<Ty> &arguments) {
    InstanceKey key = instanceKey(&info, arguments);
    auto found = instances_.find(key);
    if (found != instances_.end())
        return found->second;
    TypeBindings bindings;
    std::string debugName = info.name + "<";
    for (size_t i = 0; i < info.typeParameters.size(); ++i) {
        bindings.push_back({info.typeParameters[i], arguments[i]});
        debugName += (i == 0 ? "" : ", ") + tyName(arguments[i]);
    }
    std::vector<hir::Type *> parameters;
    std::vector<std::string> parameterNames = info.parameterNames;
    for (Ty parameter : info.parameters)
        parameters.push_back(hirType(substitute(parameter, bindings)));
    addSiteParameters(info, parameters, parameterNames);
    std::string symbol =
        "sqt." + info.module->symbolPrefix() + info.name + ".of." + std::to_string(++counter_);
    hir::Function *function = builder_.declareFunction(
        symbol, hirType(substitute(info.returnType, bindings)), parameters, parameterNames);
    builder_.setFunctionDebugName(function, debugName + ">");
    // A std member that takes a function (`map`, `filter`, `reduce`...) is inlined into its caller:
    // only then the backend sees which lambda it calls, turns the call into a direct one and
    // inlines the lambda as well (K-74: the standard library must not be slower than a hand written
    // loop).
    bool takesFunction = false;
    for (Ty parameter : info.parameters)
        takesFunction = takesFunction || parameter.is(TyKind::Function);
    if (info.module->isStandard && takesFunction && compilerMutation() != 136)
        builder_.setAlwaysInline(function);
    instances_[key] = function;
    pending_.push_back({&info, function, bindings});
    return function;
}

// The initial value of a $variable (HeavyIR demands one). A real value is stored at the
// declaration. Strings start as the immortal empty literal, so releasing a not-yet-declared slot
// can never happen and even a stray release would not touch a heap object.
hir::Value *HirEmitter::zeroValue(Ty type) {
    if (type == Ty::String)
        return builder_.constString("");
    if (type.is(TyKind::Optional))
        return optionalNone(type);
    if (type.is(TyKind::Result))
        return builder_.constZero(hirType(type));
    return builder_.constZero(hirType(type));
}

std::string HirEmitter::uniqueName(const std::string &base) {
    return base + "." + std::to_string(++counter_);
}

// A call that is no call: one load emitted in place (std/ only).
static bool isInlineRead(const TypedProgram &program, const SyntaxNode &call) {
    auto target = program.callTargets.find(&call);
    if (target == program.callTargets.end() ||
        compilerMutation() == 244) // mutation 244: an inline read counts as a call
        return false;
    Intrinsic kind = target->second->intrinsic;
    return kind == Intrinsic::StringByte || kind == Intrinsic::StringLetters;
}

// A leaf body makes no call, creates nothing with `new`, and has no loop: it ends in bounded time
// by itself, so it needs no preemption poll at its entry (K-103 asks for the poll where a thread
// can run for long).
static bool isLeafBody(const TypedProgram &program, const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Call:
        if (!isInlineRead(program, node))
            return false;
        break;
    case NodeKind::New:
    case NodeKind::Catch:
    case NodeKind::WhileStatement:
    case NodeKind::ForStatement:
    case NodeKind::ForEachStatement:
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return false;
    default:
        break;
    }
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && !isLeafBody(program, *child))
            return false;
    return true;
}

void HirEmitter::locate(const SyntaxNode &node) {
    uint32_t id = compilerMutation() == 69 ? program_.modules[0]->file->id() : node.span.file;
    const FileEntry &entry = files_.at(id); // mutation 69: every location names the entry file
    fileId_ = entry.hirFile;
    frontend::LineColumn at = entry.file->lineColumn(node.span.begin);
    builder_.setCurrentLocation(
        {fileId_, static_cast<unsigned>(at.line), static_cast<unsigned>(at.column)});
}

// The functions the program can run: every function and method of the user's files, every
// initializer of a global or field, and what they call, transitively. The standard library is large
// and every program loads it; only what is reachable is compiled (a std function nobody calls would
// only cost compile time).
std::unordered_set<const void *> HirEmitter::reachableFunctions() const {
    std::unordered_set<const void *> reached;
    std::vector<const void *> work;
    for (auto &info : program_.functions)
        if (!info->module->isStandard) {
            reached.insert(info.get());
            work.push_back(info.get());
        }
    for (const ModuleValueInfo *global : program_.globals)
        work.push_back(global);
    for (auto &method : program_.methods)
        if (!method->module->isStandard)
            work.push_back(method.get());
    for (auto &info : program_.structs) // the field defaults of a class
        if (info->classInfo != nullptr)
            work.push_back(info.get());
    while (!work.empty()) {
        const void *owner = work.back();
        work.pop_back();
        auto node = program_.useGraph.find(owner);
        if (node == program_.useGraph.end())
            continue;
        for (const auto &call : node->second.calls) {
            if (reached.insert(call.target).second)
                work.push_back(call.target);
            // `__element_text` picks a text function by the concrete type: all of them are
            // reachable
            if (isFunction(call.target) &&
                static_cast<const FunctionInfo *>(call.target)->intrinsic == Intrinsic::ElementText)
                for (auto &info : program_.functions)
                    if (info->module->isStandard &&
                        (info->name == "toString" || info->name == "quoteText" ||
                         info->name == "arrayToString") &&
                        reached.insert(info.get()).second)
                        work.push_back(info.get());
        }
    }
    return reached;
}

// True when a use-graph target is a FunctionInfo (it can also be a method of a class).
bool HirEmitter::isFunction(const void *target) const {
    if (functionSet_.empty()) {
        for (auto &info : program_.functions)
            functionSet_.insert(info.get());
        for (auto &primitive : program_.primitives) // the hidden primitives and intrinsics
            functionSet_.insert(primitive.get());
    }
    return functionSet_.count(target) != 0;
}

// The std functions that can reach `__panic` (directly or through what they call) take the call
// site as three hidden trailing parameters: file (string), line, column.
void HirEmitter::markSiteFunctions() {
    if (compilerMutation() == 142) // mutation 142: a std panic keeps pointing into std/*.sqt
        return;
    // a std function with a for-each can panic too (the array changed length while it walked)
    std::function<bool(const frontend::SyntaxNode &)> hasForEach =
        [&](const frontend::SyntaxNode &node) {
            if (node.kind == frontend::NodeKind::Lambda)
                return false;
            if ((node.kind == frontend::NodeKind::ForEachStatement ||
                 node.kind == frontend::NodeKind::ForEachExpression) &&
                node.children.size() > 1) { // only a walk over an array can find its length changed
                auto type = program_.types.find(node.children[1]);
                if (type != program_.types.end() && type->second.is(TyKind::Array))
                    return true;
            }
            for (const frontend::SyntaxNode *child : node.children)
                if (hasForEach(*child))
                    return true;
            return false;
        };
    for (auto &info : program_.functions)
        if (info->module->isStandard && info->node != nullptr && !info->builtin &&
            !info->primitive && info->intrinsic == Intrinsic::None && hasForEach(*info->node))
            info->needsSite = true;
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto &info : program_.functions) {
            if (!info->module->isStandard || info->needsSite || info->primitive ||
                info->intrinsic != Intrinsic::None || info->builtin)
                continue;
            auto node = program_.useGraph.find(info.get());
            if (node == program_.useGraph.end())
                continue;
            for (const auto &call : node->second.calls) {
                if (!isFunction(call.target))
                    continue; // a call graph target can also be a method or a class member
                auto *target = static_cast<const FunctionInfo *>(call.target);
                if (target->intrinsic == Intrinsic::Panic || target->needsSite) {
                    info->needsSite = true;
                    changed = true;
                    break;
                }
            }
        }
    }
}

void HirEmitter::addSiteParameters(const FunctionInfo &info, std::vector<hir::Type *> &parameters,
                                   std::vector<std::string> &names) {
    if (!info.needsSite)
        return;
    parameters.push_back(builder_.stringType());
    parameters.push_back(hirType(Ty::Int));
    parameters.push_back(hirType(Ty::Int));
    names.push_back("site.file");
    names.push_back("site.line");
    names.push_back("site.column");
}

// The call site handed to a function that needs one: the one this std function got itself, or the
// position of `at` in the user's file.
std::vector<hir::Value *> HirEmitter::siteArguments(const frontend::SyntaxNode &at) {
    if (siteFile_ != nullptr)
        return {siteFile_, siteLine_, siteColumn_};
    const frontend::SourceFile &file = fileOf(at);
    frontend::LineColumn position = file.lineColumn(at.span.begin);
    hir::Type *intT = hirType(Ty::Int);
    return {builder_.stringConst(file.name()),
            builder_.constSigned(intT, static_cast<int64_t>(position.line)),
            builder_.constSigned(intT, static_cast<int64_t>(position.column))};
}

void HirEmitter::declareOne(FunctionInfo &info) {
    if (!info.typeParameters.empty() || hirFunctions_.count(&info) != 0)
        return; // a generic function is copied per call (functionInstance)
    std::vector<hir::Type *> parameters;
    std::vector<std::string> parameterNames = info.parameterNames;
    for (Ty parameter : info.parameters)
        parameters.push_back(hirType(parameter));
    addSiteParameters(info, parameters, parameterNames);
    // user functions live under a prefix so they can never clash with runtime symbols or `main`
    std::string symbol = "sqt." + info.module->symbolPrefix() + info.name;
    if (info.overloadIndex != 0) // overloads share a name (#309 round 7)
        symbol += "." + std::to_string(info.overloadIndex);
    hir::Function *function =
        builder_.declareFunction(symbol, hirType(info.returnType), parameters, parameterNames);
    builder_.setFunctionDebugName(function, info.name);
    hirFunctions_[&info] = function;
    pending_.push_back({&info, function});
}

void HirEmitter::declareFunctions() {
    std::unordered_set<const void *> reachable = reachableFunctions();
    for (auto &info : program_.functions) {
        if (info->module->isStandard && reachable.count(info.get()) == 0 &&
            compilerMutation() != 135) // mutation 135: unreachable std functions are compiled too
            continue;
        declareOne(*info);
    }
}

// The std function `name` that the compiler binds (a conversion of `as`, the letter count): it is
// declared on first use together with what it calls, and every call of it is inlined.
hir::Function *HirEmitter::standardFunction(const std::string &name) {
    FunctionInfo *info = program_.standardFunctions.at(name);
    std::vector<const void *> work = {info};
    std::unordered_set<const void *> seen = {info};
    while (!work.empty()) {
        const void *owner = work.back();
        work.pop_back();
        FunctionInfo &callee = *static_cast<FunctionInfo *>(const_cast<void *>(owner));
        if (callee.module != nullptr && !callee.primitive && !callee.builtin)
            declareOne(callee);
        auto node = program_.useGraph.find(owner);
        if (node == program_.useGraph.end())
            continue;
        for (const auto &call : node->second.calls)
            if (seen.insert(call.target).second)
                work.push_back(call.target);
    }
    hir::Function *function = hirFunctions_.at(info);
    if (compilerMutation() != 126) // mutation 126: the binding is an ordinary call again
        builder_.setAlwaysInline(function);
    return function;
}

hir::Function *HirEmitter::externFunction(const std::string &name, hir::Type *parameter) {
    return externFunction(name, builder_.voidType(), {parameter});
}

hir::Function *HirEmitter::externFunction(const std::string &name, hir::Type *returnType,
                                          const std::vector<hir::Type *> &parameters) {
    if (hir::Function *existing = builder_.findFunction(name))
        return existing;
    return builder_.declareExternFunction(name, returnType, parameters);
}

// The HeavyIR type of the words that the runtime functions declared by the emitter use.
hir::Type *HirEmitter::runtimeType(hir::RuntimeType type) {
    switch (type) {
    case hir::RuntimeType::VOID:
        return builder_.voidType();
    case hir::RuntimeType::I32:
        return hirType(Ty::Int);
    case hir::RuntimeType::F64:
        return hirType(Ty::Double);
    case hir::RuntimeType::STRING:
        return builder_.stringType();
    default:
        std::abort(); // a new word needs its case here
    }
}

hir::Function *HirEmitter::runtimeExtern(hir::RuntimeId id) {
    const hir::RuntimeFunction &function = hir::runtimeFunction(id);
    std::vector<hir::Type *> parameters;
    for (size_t i = 0; i < function.parameterCount(); ++i)
        parameters.push_back(runtimeType(function.parameters[i]));
    return externFunction(function.name, runtimeType(function.result), parameters);
}

void HirEmitter::emitFunction(const PendingBody &body) {
    bindings_ = body.bindings;
    if (body.info == nullptr) {
        emitImplicitInit(body);
        return;
    }
    FunctionInfo &info = *body.info;
    info_ = &info;
    hir::Function *function = body.function;
    scopes_.clear();
    loops_.clear();
    eachIndices_.clear();
    terminated_ = false;
    builder_.beginFunction(function);
    fileName_ = nullptr;
    locate(*info.node);
    builder_.setLocation(function, {fileId_, 0, 0});
    if (!isLeafBody(program_, *info.node))
        emitSafepoint(); // the poll at the start of the entry block (K-103); a leaf function needs
                         // none
    parameterCopies_.clear();
    movableParameters_.clear();
    constructorOwned_ = info.isConstructor ? ownedConstructorParameters(&info, body.classType)
                                           : std::vector<OwnedParameter>{};
    environment_ = nullptr;
    shape_ = nullptr;
    size_t first = 0; // a lambda's first HIR parameter is its environment, a method's `this`
    self_ = nullptr;
    selfSlot_ = nullptr;
    constructing_ = nullptr;
    if (info.methodOf != nullptr && !info.isConstructor) {
        self_ = function->params[0].get();
        first = 1;
    }
    if (info.isLambda && body.callbackBox != Ty::Error) {
        first = 1;
        pushScope();
        bindCallbackCaptures(info, body.callbackBox, function->params[0].get());
    } else if (info.isLambda) {
        shape_ = body.shape;
        environment_ = function->params[0].get();
        first = 1;
        pushScope(); // the captured names, outside the parameters' scope
        for (size_t i = 0; i < info.captures.size(); ++i)
            scopes_.back().names[info.captures[i].name] = {nullptr, concrete(info.captures[i].type),
                                                           static_cast<int>(i), shape_->cells[i]};
    }
    pushScope();
    for (size_t i = 0; i < info.parameters.size(); ++i)
        bindParameter(info, i, function->params[i + first].get());
    siteFile_ = siteLine_ = siteColumn_ = nullptr;
    if (info.needsSite) { // the three hidden parameters follow the declared ones
        size_t site = info.parameters.size() + first;
        siteFile_ = function->params[site].get();
        siteLine_ = function->params[site + 1].get();
        siteColumn_ = function->params[site + 2].get();
    }
    if (info.isConstructor)
        beginConstructorBody(body.classType, startsWithSuper(info));
    emitBlock(*info.node->children[2], false); // the body's top level shares the parameters' scope
    if (info.isConstructor && !terminated_)
        emitConstructorReturn();
    // Falling off the end releases the top-level locals and the parameter copies (scope 0). A void
    // function returns, a non-void one cannot reach here on a live path (the checker proved it).
    popScope();
    if (info.isLambda && body.callbackBox != Ty::Error)
        popScope(); // the body's references to the cells
    else if (info.isLambda)
        scopes_.pop_back(); // the captures own nothing
    if (!terminated_) {
        if (info.returnType == Ty::Void)
            builder_.retVoid();
        else
            builder_.unreachable();
    }
    scopes_.clear();
    roots_.instrument(body.function);
    builder_.endFunction();
}

// The JIT calls `i64 @main()`. The user's `int main()` (32-bit) is wrapped so its result becomes
// the process exit code; a `void main()` exits with 0.
void HirEmitter::emitMainWrapper() {
    hir::Type *i64 = builder_.intType(64, true);
    hir::Function *wrapper = builder_.declareFunction("main", i64, {});
    builder_.beginFunction(wrapper);
    builder_.clearCurrentLocation();
    hir::Function *user = hirFunctions_.at(program_.main);
    if (initializer_ != nullptr && compilerMutation() != 111) // mutation 111: globals stay zero
        builder_.call(initializer_, {});
    hir::Instruction *result = builder_.call(user, {});
    if (!program_.spawns.empty() ||
        !program_.callbacks.empty()) // K-120/10: the program waits for its threads
        builder_.callRuntime(builder_.voidType(), "rt_wait_threads", {});
    releaseGlobals();
    if (program_.main->returnType == Ty::Int &&
        compilerMutation() != 27) // mutation 27: exit code lost
        builder_.ret(builder_.conv(hirType(Ty::Int), result, i64));
    else
        builder_.ret(builder_.constSigned(i64, 0));
    builder_.endFunction();
}

// The lowering binds an instruction result only when it has a name (or a $variable destination), so
// every value-producing instruction the emitter left unnamed gets a block-local name here.
static void nameTemporaries(hir::Module &module) {
    for (const auto &function : module.functions()) {
        unsigned next = 0;
        for (const auto &block : function->blocks)
            for (const auto &instruction : block->insts)
                if (!instruction->type->isVoid() && instruction->name.empty() &&
                    instruction->dest == nullptr)
                    instruction->name = "t" + std::to_string(++next);
    }
}

void HirEmitter::emit() {
    markSiteFunctions();
    declareFunctions();
    declareClasses();
    declareGlobals();
    emitGlobalInitializers(); // before the queue is drained: lambdas in an initializer join it
    // Bodies found on the way (lambdas, generic copies) are appended and emitted in turn.
    for (size_t i = 0; i < pending_.size(); ++i) {
        PendingBody body = pending_[i];
        emitFunction(body);
    }
    bindings_.clear();
    emitSpawnThunks();
    emitCallbackLoops();
    emitMainWrapper();
    nameTemporaries(module_);
}

} // namespace saqut::compiler
