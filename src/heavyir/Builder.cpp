// HeavyIR Builder: types, functions, blocks and $variables (instructions are in
// BuilderInstructions.cpp). Design and error contract: Builder.h. Ownership table:
// docs/heavyir-ownership.md.
#include "heavyir/Builder.h"
#include "heavyir/BuilderMutation.h"

#include <algorithm>
#include <stdexcept>

namespace saqut::hir {

Builder::Builder(Module &module) : module_(module) {}

Builder::~Builder() {
    if (function_)
        endFunction();
}

// ---------------------------------------------------------------- file and location

unsigned Builder::addFile(const std::string &path) { return module_.addFile(path); }

void Builder::setLocation(Instruction *instruction, SrcLoc location) {
    instruction->loc = location;
}
void Builder::setLocation(Var *variable, SrcLoc location) { variable->loc = location; }
void Builder::setLocation(Function *function, SrcLoc location) { function->loc = location; }

void Builder::setAlwaysInline(Function *function, bool alwaysInline) {
    function->alwaysInline = alwaysInline;
}

void Builder::setParameterOwned(Function *function, size_t index, bool owned) {
    if (index >= function->params.size())
        throw std::logic_error("Builder: @" + function->name + " has no parameter " +
                               std::to_string(index));
    function->params[index]->owned = owned;
}

// ---------------------------------------------------------------- types

bool Builder::isReservedTypeName(const std::string &name) {
    static const char *const kReserved[] = {"void", "bool", "string", "array", "opt",  "fn",
                                            "f32",  "f64",  "true",   "false", "null", "zeroinit"};
    for (const char *reserved : kReserved)
        if (name == reserved)
            return true;
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    return builderMutation() != 15 && name.size() > 1 && (name[0] == 'i' || name[0] == 'u') &&
           std::all_of(name.begin() + 1, name.end(), isDigit);
}

TypeDef *Builder::declareType(const std::string &name, bool isObject) {
    if (isReservedTypeName(name) || module_.types.getDef(name))
        return nullptr;
    return module_.types.addDef(name, isObject);
}

FnTable *Builder::declareFunctionTable(const std::string &name) {
    if (module_.types.getTable(name) != nullptr)
        return nullptr;
    return module_.types.addTable(name);
}

int Builder::addSlot(FnTable *table, const std::string &name, Type *functionType) {
    if (table->slotIndex(name) >= 0)
        return -1;
    table->slots.push_back({name, functionType});
    return static_cast<int>(table->slots.size()) - 1;
}

int Builder::addField(TypeDef *definition, const std::string &name, Type *type) {
    if (builderMutation() != 17 && definition->fieldIndex(name) >= 0)
        return -1;
    definition->fields.push_back({name, type, ""});
    return (int)definition->fields.size() - 1;
}

void Builder::setFieldDebugName(TypeDef *definition, int field, const std::string &name) {
    if (field < 0 || (size_t)field >= definition->fields.size())
        throw std::logic_error("Builder: debug field index " + std::to_string(field) + ", " +
                               definition->name + " has " +
                               std::to_string(definition->fields.size()) + " fields");
    definition->fields[field].dbgName = name;
}

// ---------------------------------------------------------------- functions

Function *Builder::declareFunctionImpl(const std::string &name, Type *returnType,
                                       std::vector<Type *> parameters,
                                       const std::vector<std::string> &parameterNames,
                                       bool isExtern) {
    if (module_.getFunction(name))
        return nullptr;
    if (!parameterNames.empty() && parameterNames.size() != parameters.size())
        throw std::logic_error("Builder: @" + name + " has " +
                               std::to_string(parameterNames.size()) + " parameter names, " +
                               std::to_string(parameters.size()) + " parameters");
    Function *function = module_.addFunction(name, returnType, parameters);
    function->isExtern = isExtern;
    for (size_t i = 0; i < parameterNames.size(); ++i)
        function->params[i]->name = parameterNames[i];
    return function;
}

Function *Builder::declareFunction(const std::string &name, Type *returnType,
                                   std::vector<Type *> parameters,
                                   const std::vector<std::string> &parameterNames) {
    return declareFunctionImpl(name, returnType, std::move(parameters), parameterNames, false);
}

Function *Builder::declareExternFunction(const std::string &name, Type *returnType,
                                         std::vector<Type *> parameters,
                                         const std::vector<std::string> &parameterNames) {
    return declareFunctionImpl(name, returnType, std::move(parameters), parameterNames, true);
}

void Builder::requireOpenFunction(const char *what) const {
    if (!function_)
        throw std::logic_error(std::string("Builder: ") + what +
                               ": no open function (beginFunction)");
}

void Builder::beginFunction(Function *function) {
    if (function_)
        throw std::logic_error("Builder: @" + function_->name +
                               " is still open (call endFunction first)");
    if (function->isExtern)
        throw std::logic_error("Builder: extern @" + function->name + " cannot have a body");
    if (builderMutation() != 16 && !function->blocks.empty())
        throw std::logic_error("Builder: @" + function->name + " already has a body");
    function_ = function;
    pendingBlocks_.clear();
    block_ = function->addBlock("entry");
    insertInitializers_ = false;
}

void Builder::endFunction() {
    requireOpenFunction("endFunction");
    for (auto &block : pendingBlocks_)
        function_->blocks.push_back(std::move(block));
    pendingBlocks_.clear();
    function_ = nullptr;
    block_ = nullptr;
    insertInitializers_ = false;
}

// ---------------------------------------------------------------- blocks

Block *Builder::entryBlock() const {
    requireOpenFunction("entryBlock");
    return function_->blocks.front().get();
}

Block *Builder::declareBlock(const std::string &name) {
    requireOpenFunction("declareBlock");
    for (auto &block : function_->blocks)
        if (builderMutation() != 9 && block->name == name)
            return block.get();
    for (auto &block : pendingBlocks_)
        if (block->name == name)
            return block.get();
    pendingBlocks_.push_back(std::make_unique<Block>(name, function_));
    return pendingBlocks_.back().get();
}

bool Builder::placeBlock(Block *block) {
    requireOpenFunction("placeBlock");
    auto found =
        std::find_if(pendingBlocks_.begin(), pendingBlocks_.end(),
                     [&](const std::unique_ptr<Block> &pending) { return pending.get() == block; });
    if (found == pendingBlocks_.end())
        return false;
    if (builderMutation() == 3)
        function_->blocks.insert(function_->blocks.begin(), std::move(*found));
    else
        function_->blocks.push_back(std::move(*found));
    pendingBlocks_.erase(found);
    return true;
}

bool Builder::isPlaced(const Block *block) const {
    requireOpenFunction("isPlaced");
    return std::any_of(function_->blocks.begin(), function_->blocks.end(),
                       [&](const std::unique_ptr<Block> &placed) { return placed.get() == block; });
}

Block *Builder::appendBlock(const std::string &name) {
    Block *block = declareBlock(name);
    return placeBlock(block) ? block : nullptr;
}

std::vector<Block *> Builder::unplacedBlocks() const {
    requireOpenFunction("unplacedBlocks");
    std::vector<Block *> result;
    for (auto &block : pendingBlocks_)
        result.push_back(block.get());
    return result;
}

void Builder::setInsertionBlock(Block *block) {
    requireOpenFunction("setInsertionBlock");
    if (block->parent != function_)
        throw std::logic_error("Builder: block '" + block->name +
                               "' does not belong to the open function (@" + function_->name + ")");
    block_ = block;
    insertInitializers_ = false;
}

void Builder::setInsertionInitializers() {
    requireOpenFunction("setInsertionInitializers");
    insertInitializers_ = true;
}

// ---------------------------------------------------------------- $variables

Var *Builder::declareVariable(Type *type, const std::string &name, Value *init) {
    requireOpenFunction("declareVariable");
    if (builderMutation() != 5 && function_->getVar(name))
        return nullptr;
    Var *variable = function_->addVar(type, name, init);
    variable->loc = currentLocation_;
    return variable;
}

Var *Builder::declareVariableFrom(Type *type, const std::string &name, Instruction *init) {
    requireOpenFunction("declareVariableFrom");
    bool isInitializer =
        std::any_of(function_->initInsts.begin(), function_->initInsts.end(),
                    [&](const std::unique_ptr<Instruction> &owned) { return owned.get() == init; });
    if (!isInitializer)
        throw std::logic_error(
            "Builder: $" + name +
            " initial instruction must be produced under setInsertionInitializers");
    Var *variable = declareVariable(type, name, nullptr);
    if (variable)
        variable->initInst = init;
    return variable;
}

Var *Builder::declareUninitializedVariable(Type *type, const std::string &name) {
    Var *variable = declareVariable(type, name, nullptr);
    if (variable)
        variable->uninit = true;
    return variable;
}

Var *Builder::findVariable(const std::string &name) const {
    requireOpenFunction("findVariable");
    return function_->getVar(name);
}

bool Builder::markShareable(Type *type) {
    if (module_.isShareable(type))
        return false;
    module_.shareable.push_back(type);
    return true;
}

} // namespace saqut::hir
