// HIR generation: module level (issue #312). Types, function declarations, the `main` wrapper and
// the per-function frame. Expressions, statements and RC helpers are in the HirEmitter*.cpp files.
#include "compiler/HirEmitter.h"

#include "compiler/CompilerMutation.h"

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
    switch (type.kind()) {
    case TyKind::Bool:
        return builder_.boolType();
    case TyKind::Byte:
        return builder_.intType(8, false);
    case TyKind::Int:
    case TyKind::Enum: // docs/LANGUAGE.md 7.8: an enum is an int at run time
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
        return structDefinition(type.structInfo())->type;
    case TyKind::Result:
        return resultStruct(type)->type;
    case TyKind::Function: { // a lambda value: function + environment (LANGUAGE 5.8)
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
hir::TypeDef *HirEmitter::structDefinition(StructInfo *info) {
    auto found = structDefinitions_.find(info);
    if (found != structDefinitions_.end())
        return found->second;
    std::string prefix = info->module == nullptr ? "" : info->module->symbolPrefix();
    hir::TypeDef *definition = builder_.declareObject("sqt." + prefix + info->name);
    builder_.setTypeDebugName(definition, info->name);
    builder_.setTypeDebugKind(definition, info->classInfo != nullptr ? "class" : "struct");
    structDefinitions_[info] = definition;
    if (info->classInfo != nullptr && info->classInfo->base != nullptr) // its fields come first
        builder_.setPrefix(definition, structDefinition(info->classInfo->base));
    for (const FieldInfo &field : info->fields)
        builder_.addField(definition, field.name, hirType(field.type));
    return definition;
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

void HirEmitter::locate(const SyntaxNode &node) {
    uint32_t id = compilerMutation() == 69 ? program_.modules[0]->file->id() : node.span.file;
    const FileEntry &entry = files_.at(id); // mutation 69: every location names the entry file
    fileId_ = entry.hirFile;
    frontend::LineColumn at = entry.file->lineColumn(node.span.begin);
    builder_.setCurrentLocation(
        {fileId_, static_cast<unsigned>(at.line), static_cast<unsigned>(at.column)});
}

void HirEmitter::declareFunctions() {
    for (auto &info : program_.functions) {
        std::vector<hir::Type *> parameters;
        for (Ty parameter : info->parameters)
            parameters.push_back(hirType(parameter));
        // user functions live under a prefix so they can never clash with runtime symbols or `main`
        std::string symbol = "sqt." + info->module->symbolPrefix() + info->name;
        if (info->overloadIndex != 0) // overloads share a name (#309 round 7)
            symbol += "." + std::to_string(info->overloadIndex);
        hir::Function *function = builder_.declareFunction(symbol, hirType(info->returnType),
                                                           parameters, info->parameterNames);
        builder_.setFunctionDebugName(function, info->name);
        hirFunctions_[info.get()] = function;
    }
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

void HirEmitter::emitFunction(FunctionInfo &info) {
    info_ = &info;
    hir::Function *function = hirFunctions_.at(&info);
    scopes_.clear();
    loops_.clear();
    terminated_ = false;
    builder_.beginFunction(function);
    fileName_ = nullptr;
    locate(*info.node);
    builder_.setLocation(function, {fileId_, 0, 0});
    parameterCopies_.clear();
    environment_ = nullptr;
    shape_ = nullptr;
    size_t first = 0; // a lambda's first HIR parameter is its environment, a method's `this`
    self_ = nullptr;
    constructing_ = nullptr;
    if (info.methodOf != nullptr && !info.isConstructor) {
        self_ = function->params[0].get();
        first = 1;
    }
    if (info.isLambda) {
        shape_ = &lambdaShapes_.at(&info);
        environment_ = function->params[0].get();
        first = 1;
        pushScope(); // the captured names, outside the parameters' scope
        for (size_t i = 0; i < info.captures.size(); ++i)
            scopes_.back().names[info.captures[i].name] = {nullptr, info.captures[i].type,
                                                           static_cast<int>(i)};
    }
    pushScope();
    for (size_t i = 0; i < info.parameters.size(); ++i)
        bindParameter(info, i, function->params[i + first].get());
    if (info.isConstructor)
        beginConstructorBody(*info.methodOf, startsWithSuper(info));
    emitBlock(*info.node->children[2], false); // the body's top level shares the parameters' scope
    if (info.isConstructor && !terminated_)
        emitConstructorReturn();
    // Falling off the end releases the top-level locals and the parameter copies (scope 0). A void
    // function returns, a non-void one cannot reach here on a live path (the checker proved it).
    popScope();
    if (info.isLambda)
        scopes_.pop_back(); // the captures own nothing
    if (!terminated_) {
        if (info.returnType == Ty::Void)
            builder_.retVoid();
        else
            builder_.unreachable();
    }
    scopes_.clear();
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
    hir::Instruction *result = builder_.call(user, {});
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
    declareFunctions();
    declareClasses();
    auto emitWithLambdas = [&](FunctionInfo &info) {
        emitFunction(info);
        // lambda bodies found on the way (they may contain lambdas themselves)
        while (!pendingLambdas_.empty()) {
            FunctionInfo *lambda = pendingLambdas_.back();
            pendingLambdas_.pop_back();
            emitFunction(*lambda);
        }
    };
    for (auto &info : program_.functions)
        emitWithLambdas(*info);
    for (auto &method : program_.methods)
        if (!method->methodOf->classInfo->isInterface)
            emitWithLambdas(*method);
    for (auto &info : program_.structs)
        if (info->classInfo != nullptr && !info->classInfo->isInterface &&
            info->classInfo->constructor == nullptr)
            emitImplicitInit(*info);
    if (codePointCounter_ != nullptr)
        emitCodePointCounter();
    emitMainWrapper();
    nameTemporaries(module_);
}

} // namespace saqut::compiler
