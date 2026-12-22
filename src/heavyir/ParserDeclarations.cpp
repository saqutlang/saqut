// The .hir parser: type fields, types, constants, operands, function header/body and
// $variables. IR is built only through the Builder; forward references (block, %temporary) are
// resolved with the Builder's forward-reference functions.
#include "heavyir/HeavyIrParser.h"

#include <cstdlib>

namespace saqut::hir::detail {

// ---------------------------------------------------------------- type fields and types

void HeavyIrParser::parseFields() {
    ++position_;
    TypeDef *definition = builder_.findType(expectIdentifierName());
    if (acceptPunctuation(":")) { // obj Dog : Animal { ... }: the layout prefix
        Token prefixToken = current();
        std::string prefixName = expectIdentifierName();
        TypeDef *prefix = builder_.findType(prefixName);
        if (!prefix)
            fail(prefixToken, "undefined type '" + prefixName + "'");
        builder_.setPrefix(definition, prefix);
    }
    if (current().text == "atomic_rc") { // counted atomically by the runtime
        ++position_;
        definition->atomicRc = true;
    }
    expectPunctuation("{");
    skipNewlines();
    if (!atPunctuation("}"))
        do {
            skipNewlines();
            Token fieldToken = current();
            std::string fieldName = expectIdentifierName();
            expectPunctuation(":");
            Type *fieldType = parseType();
            if (builder_.addField(definition, fieldName, fieldType) < 0)
                fail(fieldToken, "field '" + fieldName + "' defined twice in the type");
            skipNewlines();
        } while (acceptPunctuation(","));
    skipNewlines();
    expectPunctuation("}");
}

// fntable Name { slot: fn(P...) -> R, ... }  (pass 1: the name, pass 2: the slots)
void HeavyIrParser::parseTableDirective(int pass) {
    if (pass != 1 && pass != 2) {
        skipLine();
        return;
    }
    ++position_;
    Token nameToken = current();
    std::string name = expectIdentifierName();
    if (pass == 1) {
        FnTable *table = builder_.declareFunctionTable(name);
        if (!table)
            fail(nameToken, "function table " + name + " defined twice");
        table->textLine = nameToken.line;
        table->textCol = nameToken.column;
        skipLine();
        return;
    }
    FnTable *table = builder_.findFunctionTable(name);
    expectPunctuation("{");
    skipNewlines();
    if (!atPunctuation("}"))
        do {
            skipNewlines();
            Token slotToken = current();
            std::string slot = expectIdentifierName();
            expectPunctuation(":");
            if (builder_.addSlot(table, slot, parseType()) < 0)
                fail(slotToken, "slot '" + slot + "' defined twice in the function table");
            skipNewlines();
        } while (acceptPunctuation(","));
    skipNewlines();
    expectPunctuation("}");
}

// shareable T  (pass 3: types exist)
void HeavyIrParser::parseShareableDirective(int pass) {
    if (pass != 3) {
        skipLine();
        return;
    }
    ++position_;
    Token typeToken = current();
    Type *type = parseType();
    if (!type->isObj() && !type->isArray())
        fail(typeToken, "shareable needs an obj or array type, not " + type->str());
    if (!builder_.markShareable(type))
        fail(typeToken, type->str() + " is marked shareable twice");
}

// global T @name  (pass 3: types exist, every function body comes later)
void HeavyIrParser::parseGlobalDirective(int pass) {
    if (pass != 3) {
        skipLine();
        return;
    }
    ++position_;
    Type *type = parseType();
    if (!at(TokenKind::Global))
        fail("expected a global name (@name)");
    Token nameToken = next();
    GlobalVariable *global = builder_.declareGlobal(nameToken.text, type);
    if (!global)
        fail(nameToken, "global @" + nameToken.text + " defined twice");
    global->textLine = nameToken.line;
    global->textCol = nameToken.column;
}

FnTable *HeavyIrParser::tableReference() {
    Token token = current();
    std::string name = expectIdentifierName();
    FnTable *table = builder_.findFunctionTable(name);
    if (!table)
        fail(token, "undefined function table '" + name + "'");
    return table;
}

// fntables Dog { Animal.virtual: [@a, @b], Speaker: [@c] }
void HeavyIrParser::parseTableImplementations() {
    ++position_;
    Token typeToken = current();
    TypeDef *definition = builder_.findType(expectIdentifierName());
    if (!definition)
        fail(typeToken, "undefined type '" + typeToken.text + "'");
    expectPunctuation("{");
    skipNewlines();
    if (!atPunctuation("}"))
        do {
            skipNewlines();
            FnTable *table = tableReference();
            expectPunctuation(":");
            expectPunctuation("[");
            std::vector<Function *> functions;
            if (!atPunctuation("]"))
                do {
                    if (!at(TokenKind::Global))
                        fail("expected a function name (@name)");
                    Token functionToken = next();
                    Function *function = builder_.findFunction(functionToken.text);
                    if (!function)
                        fail(functionToken, "undefined function @" + functionToken.text);
                    functions.push_back(function);
                } while (acceptPunctuation(","));
            expectPunctuation("]");
            builder_.addTableImplementation(definition, table, functions);
            skipNewlines();
        } while (acceptPunctuation(","));
    skipNewlines();
    expectPunctuation("}");
}

Type *HeavyIrParser::parseType() {
    Token token = current();
    if (!at(TokenKind::Identifier))
        fail("expected a type, found '" + describe(token) + "'");
    ++position_;
    const std::string &name = token.text;
    if (name == "void")
        return builder_.voidType();
    if (name == "bool")
        return builder_.boolType();
    if (name == "string")
        return builder_.stringType();
    if (name == "f32")
        return builder_.floatType(32);
    if (name == "f64")
        return builder_.floatType(64);
    if (name == "anyobj") {
        expectPunctuation("<");
        FnTable *table = tableReference();
        expectPunctuation(">");
        return builder_.anyObjectType(table);
    }
    if (name == "array" || name == "opt" || name == "stackref") {
        expectPunctuation("<");
        Type *element = parseType();
        expectPunctuation(">");
        if (name == "stackref")
            return builder_.stackRefType(element);
        return name == "array" ? builder_.arrayType(element) : builder_.optType(element);
    }
    if (name == "fn" || name == "bound") {
        expectPunctuation("(");
        std::vector<Type *> parameters;
        if (!atPunctuation(")"))
            do
                parameters.push_back(parseType());
            while (acceptPunctuation(","));
        expectPunctuation(")");
        expectPunctuation("->");
        Type *returnType = parseType();
        if (name == "bound")
            return builder_.boundType(returnType, parameters);
        return builder_.functionType(returnType, parameters);
    }
    bool sizedInteger = name.size() > 1 && (name[0] == 'i' || name[0] == 'u') &&
                        std::all_of(name.begin() + 1, name.end(), isDigit);
    if (sizedInteger) {
        unsigned bits = (unsigned)std::stoul(name.substr(1));
        if (bits == 8 || bits == 16 || bits == 32 || bits == 64)
            return builder_.intType(bits, name[0] == 'i');
    }
    if (TypeDef *definition = builder_.findType(name))
        return definition->type;
    // `weak.Node`: the box type of a weak reference to Node (made on first use)
    if (name.compare(0, 5, "weak.") == 0)
        if (TypeDef *target = builder_.findType(name.substr(5)))
            if (target->isObj)
                return builder_.weakBoxType(target->type);
    fail(token, "undefined type '" + name + "'");
}

// ---------------------------------------------------------------- values

bool HeavyIrParser::atValue() const {
    if (at(TokenKind::Local) || at(TokenKind::Variable) || at(TokenKind::Number))
        return true;
    return atIdentifier("true") || atIdentifier("false") || atIdentifier("null") ||
           atIdentifier("zeroinit");
}

Value *HeavyIrParser::integerConstant(const Token &token, Type *type) {
    if (!type->isInt())
        fail(token, "a number cannot be given to type " + type->str());
    if (token.text.find_first_of(".eE") != std::string::npos)
        fail(token, "expected an integer for " + type->str());
    bool negative = token.text[0] == '-';
    if (negative && !type->isSigned)
        fail(token, "unsigned " + type->str() + " cannot be negative");
    u128 value = 0;
    for (size_t i = negative ? 1 : 0; i < token.text.size(); ++i)
        if (token.text[i] != '_')
            value = value * 10 + (u128)(token.text[i] - '0');
    // range check (constants are also subject to the narrowing rule)
    unsigned bits = type->bits;
    u128 limit =
        type->isSigned ? ((u128)1 << (bits - 1)) - (negative ? 0 : 1) : (((u128)1 << bits) - 1);
    if (value > limit)
        fail(token, token.text + " " + type->str() + " does not fit the range of " + type->str());
    return builder_.constInt(type, negative ? (u128)(-(__int128)value) : value);
}

Value *HeavyIrParser::constant(const Token &token, Type *type) {
    if (token.kind == TokenKind::Number) {
        if (type->isFloat())
            return builder_.constFloat(type, std::strtod(token.text.c_str(), nullptr));
        return integerConstant(token, type);
    }
    if (token.text == "true" || token.text == "false") {
        if (!type->isBool())
            fail(token, token.text + " can only be bool");
        return builder_.constBool(token.text == "true");
    }
    if (token.text == "null")
        return builder_.constNull(type); // the verifier catches it if it is not opt
    if (token.text == "zeroinit")
        return builder_.constZero(type); // the verifier catches it if it is not zeroable
    fail(token, "expected a value, found '" + describe(token) + "'");
}

Var *HeavyIrParser::variableReference(const Token &token) {
    Var *variable = builder_.findVariable(token.text);
    if (!variable)
        fail(token, "undefined variable $" + token.text +
                        " (declare it at the start of the function with 'var T $" + token.text +
                        " = ...')");
    return variable;
}

// Appends the operand to operands_; if it is a %temporary that is not defined yet it puts nullptr
// and records it to fill in later
void HeavyIrParser::operand(Type *type) {
    if (!atValue())
        fail("expected a value, found '" + describe(current()) + "'");
    Token token = next();
    if (token.kind == TokenKind::Variable) {
        operands_.push_back(variableReference(token));
        return;
    }
    if (token.kind == TokenKind::Local) {
        auto found = locals_.find(token.text);
        if (found != locals_.end()) {
            operands_.push_back(found->second);
        } else {
            operands_.push_back(nullptr);
            pendingOperands_.push_back({operands_.size() - 1, token});
        }
        return;
    }
    operands_.push_back(constant(token, type));
}

// ---------------------------------------------------------------- function header

Function *HeavyIrParser::parseFunctionHeader(bool create) {
    Token keyword = next();
    bool isExtern = keyword.text == "extern";
    bool alwaysInline = !isExtern && atIdentifier("alwaysinline");
    if (alwaysInline)
        next();
    Type *returnType = parseType();
    if (!at(TokenKind::Global))
        fail("expected a function name (@name)");
    Token nameToken = next();
    expectPunctuation("(");
    std::vector<Type *> parameters;
    std::vector<std::string> names;
    std::vector<size_t> ownedParameters;
    if (!atPunctuation(")"))
        do {
            // `owned` before the type (a type named `owned` is followed by `%name`, `,` or `)`)
            if (atIdentifier("owned") && peek().kind != TokenKind::Local &&
                !peekPunctuation(",") && !peekPunctuation(")")) {
                next();
                ownedParameters.push_back(parameters.size());
            }
            parameters.push_back(parseType());
            names.push_back(at(TokenKind::Local) ? next().text : "");
        } while (acceptPunctuation(","));
    expectPunctuation(")");
    SrcLoc location;
    if (atLocation())
        location = parseLocation();
    if (!create)
        return builder_.findFunction(nameToken.text);
    if (builder_.findFunction(nameToken.text))
        fail(nameToken, "@" + nameToken.text + " defined twice");
    Function *function =
        isExtern ? builder_.declareExternFunction(nameToken.text, returnType, parameters, names)
                 : builder_.declareFunction(nameToken.text, returnType, parameters, names);
    builder_.setLocation(function, location);
    builder_.setAlwaysInline(function, alwaysInline);
    for (size_t index : ownedParameters)
        builder_.setParameterOwned(function, index);
    function->textLine = keyword.line;
    return function;
}

// ---------------------------------------------------------------- blocks

Block *HeavyIrParser::blockNamed(const Token &name) {
    blockFirstUse_.emplace(
        name.text,
        name); // only the first reference: the "undefined block" error points there
    return builder_.declareBlock(name.text);
}

Block *HeavyIrParser::blockReference() {
    if (!at(TokenKind::Identifier))
        fail("expected a block name, found '" + describe(current()) + "'");
    return blockNamed(next());
}

// The `name {` line (two tokens already consumed): rejects reopening entry and a double definition
void HeavyIrParser::parseBlockHeader(const Token &name, Block *entry, BodyState &state) {
    Block *block = blockNamed(name);
    if (block == entry) {
        if (state.seenBlock || !entry->insts.empty())
            fail(name, "block 'entry' already exists");
    } else {
        if (builder_.isPlaced(block))
            fail(name, "block '" + name.text + "' defined twice");
        builder_.placeBlock(block);
    }
    block->textLine = name.line;
    block->textCol = name.column;
    builder_.setInsertionBlock(block);
    state.inBlock = state.seenBlock = true;
    expectEndOfLine();
}

// ---------------------------------------------------------------- $variables

void HeavyIrParser::parseVariable() {
    Token keyword = next();
    Type *type = parseType();
    if (!at(TokenKind::Variable))
        fail("expected a variable name ($name)");
    Token nameToken = next();
    if (builder_.findVariable(nameToken.text))
        fail(nameToken, "$" + nameToken.text + " declared twice");
    if (!atPunctuation("="))
        fail(nameToken, "$" + nameToken.text + " requires an initial value ('var T $" +
                            nameToken.text + " = ...') (for late initialization write '= uninit')");
    ++position_;
    Var *variable = nullptr;
    if (atIdentifier("uninit")) {
        ++position_;
        variable = builder_.declareUninitializedVariable(type, nameToken.text);
    } else {
        variable = parseVariableInitializer(type, nameToken);
    }
    variable->textLine = keyword.line;
    variable->textCol = keyword.column;
    if (atLocation())
        builder_.setLocation(variable, parseLocation());
}

// an owned (+1) instruction, a string literal, a %parameter or a constant
Var *HeavyIrParser::parseVariableInitializer(Type *type, const Token &nameToken) {
    Token first = current();
    Op opcode;
    if (at(TokenKind::Identifier) && lookupOpcode(first.text, opcode)) {
        ++position_;
        builder_.setInsertionInitializers();
        Instruction *initializer = parseBody(opcode, first.text, first, "");
        initializer->textLine = first.line;
        initializer->textCol = first.column;
        builder_.setInsertionBlock(builder_.entryBlock()); // 'var' declarations come before entry
        return builder_.declareVariableFrom(type, nameToken.text, initializer);
    }
    Value *init = nullptr;
    if (at(TokenKind::String)) {
        init = builder_.constString(next().text);
    } else if (at(TokenKind::Local)) {
        ++position_;
        auto found = locals_.find(first.text);
        if (found == locals_.end() || found->second->vkind != ValueKind::Param)
            fail(first, "only a %parameter can be used as the initial value");
        init = found->second;
    } else if (atValue() && !at(TokenKind::Variable)) {
        init = constant(next(), type);
    } else {
        fail("the initial value must be a constant, a %parameter or a \"string\"");
    }
    return builder_.declareVariable(type, nameToken.text, init);
}

// ---------------------------------------------------------------- function body

void HeavyIrParser::parseFunction() {
    bool isExtern = atIdentifier("extern");
    Function *function = parseFunctionHeader(false);
    if (isExtern) {
        if (atPunctuation("{"))
            fail("an extern function cannot have a body");
        return;
    }
    function_ = function;
    builder_.beginFunction(function); // opens the entry block and makes it the insertion point
    locals_.clear();
    blockFirstUse_.clear();
    fixups_.clear();
    for (auto &parameter : function->params)
        if (!parameter->name.empty()) {
            if (locals_.count(parameter->name))
                fail("parameter name %" + parameter->name + " is repeated");
            locals_[parameter->name] = parameter.get();
        }
    Token open = current();
    expectPunctuation("{");
    skipNewlines();
    Block *entry = builder_.entryBlock();
    entry->textLine = open.line;
    entry->textCol = open.column;
    BodyState state;
    while (parseBodyItem(open, entry, state)) {
    }
    resolveForwardOperands();
    for (Block *block : builder_.unplacedBlocks())
        fail(blockFirstUse_[block->name], "undefined block '" + block->name + "'");
    builder_.endFunction();
    function_ = nullptr;
}

// Parses one item in the body (var, block header, instruction or the closing brace); false once the
// body is closed
bool HeavyIrParser::parseBodyItem(const Token &open, Block *entry, BodyState &state) {
    skipNewlines();
    if (at(TokenKind::EndOfFile))
        fail(open, "function body is not closed");
    if (atPunctuation("}")) {
        ++position_;
        if (!state.inBlock)
            return false;
        state.inBlock = false;
        expectEndOfLine();
        return true;
    }
    if (atIdentifier("var") && !peekPunctuation("{")) {
        if (state.seenInstruction || state.seenBlock)
            fail("'var' declarations must be at the start of the function");
        parseVariable();
        expectEndOfLine();
        return true;
    }
    if (at(TokenKind::Identifier) && peekPunctuation("{")) {
        Token name = current();
        if (state.inBlock)
            fail(name, "blocks cannot be nested");
        position_ += 2;
        parseBlockHeader(name, entry, state);
        return true;
    }
    if (state.seenBlock && !state.inBlock)
        fail("instructions cannot sit between blocks (write them inside a block)");
    parseInstruction();
    state.seenInstruction = true;
    expectEndOfLine();
    return true;
}

// %temporaries defined later: their uses are filled in now (an error if missing)
void HeavyIrParser::resolveForwardOperands() {
    for (const Fixup &fixup : fixups_) {
        auto found = locals_.find(fixup.token.text);
        if (found == locals_.end())
            fail(fixup.token, "undefined value %" + fixup.token.text);
        builder_.replaceOperand(fixup.instruction, fixup.index, found->second);
    }
}

} // namespace saqut::hir::detail
