// .hir ayrıştırıcısı: tip alanları, tipler, sabitler, operandlar, fonksiyon başlığı/gövdesi ve
// $değişkenler. IR yalnız Builder ile kurulur; ileri başvurular (blok, %geçici) Builder'ın ileri
// başvuru işlevleriyle çözülür.
#include "heavyir/HeavyIrParser.h"

#include <cstdlib>

namespace saqut::hir::detail {

// ---------------------------------------------------------------- tip alanları ve tipler

void HeavyIrParser::parseFields() {
    ++position_;
    TypeDef *definition = builder_.findType(expectIdentifierName());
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
                fail(fieldToken, "tipte '" + fieldName + "' alanı iki kez tanımlandı");
            skipNewlines();
        } while (acceptPunctuation(","));
    skipNewlines();
    expectPunctuation("}");
}

Type *HeavyIrParser::parseType() {
    Token token = current();
    if (!at(TokenKind::Identifier))
        fail("tip bekleniyor, '" + describe(token) + "' bulundu");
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
    if (name == "array" || name == "opt") {
        expectPunctuation("<");
        Type *element = parseType();
        expectPunctuation(">");
        return name == "array" ? builder_.arrayType(element) : builder_.optType(element);
    }
    if (name == "fn") {
        expectPunctuation("(");
        std::vector<Type *> parameters;
        if (!atPunctuation(")"))
            do
                parameters.push_back(parseType());
            while (acceptPunctuation(","));
        expectPunctuation(")");
        expectPunctuation("->");
        Type *returnType = parseType();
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
    fail(token, "tanımsız tip '" + name + "'");
}

// ---------------------------------------------------------------- değerler

bool HeavyIrParser::atValue() const {
    if (at(TokenKind::Local) || at(TokenKind::Variable) || at(TokenKind::Number))
        return true;
    return atIdentifier("true") || atIdentifier("false") || atIdentifier("null") ||
           atIdentifier("zeroinit");
}

Value *HeavyIrParser::integerConstant(const Token &token, Type *type) {
    if (!type->isInt())
        fail(token, "sayı " + type->str() + " tipine verilemez");
    if (token.text.find_first_of(".eE") != std::string::npos)
        fail(token, type->str() + " için tamsayı bekleniyor");
    bool negative = token.text[0] == '-';
    if (negative && !type->isSigned)
        fail(token, "işaretsiz " + type->str() + " negatif olamaz");
    u128 value = 0;
    for (size_t i = negative ? 1 : 0; i < token.text.size(); ++i)
        if (token.text[i] != '_')
            value = value * 10 + (u128)(token.text[i] - '0');
    // aralık kontrolü (sabitler de daraltma kuralına tabi)
    unsigned bits = type->bits;
    u128 limit =
        type->isSigned ? ((u128)1 << (bits - 1)) - (negative ? 0 : 1) : (((u128)1 << bits) - 1);
    if (value > limit)
        fail(token, token.text + " " + type->str() + " aralığına sığmıyor");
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
            fail(token, token.text + " sadece bool olabilir");
        return builder_.constBool(token.text == "true");
    }
    if (token.text == "null")
        return builder_.constNull(type); // opt dışı ise verifier yakalar
    if (token.text == "zeroinit")
        return builder_.constZero(type); // zeroable değilse verifier yakalar
    fail(token, "değer bekleniyor, '" + describe(token) + "' bulundu");
}

Var *HeavyIrParser::variableReference(const Token &token) {
    Var *variable = builder_.findVariable(token.text);
    if (!variable)
        fail(token, "tanımsız değişken $" + token.text + " (fonksiyon başında 'var T $" +
                        token.text + " = ...' ile bildirin)");
    return variable;
}

// Operandı operands_'a ekler; henüz tanımlanmamış %geçici ise nullptr koyar ve sonradan doldurmak
// üzere kaydeder
void HeavyIrParser::operand(Type *type) {
    if (!atValue())
        fail("değer bekleniyor, '" + describe(current()) + "' bulundu");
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

// ---------------------------------------------------------------- fonksiyon başlığı

Function *HeavyIrParser::parseFunctionHeader(bool create) {
    Token keyword = next();
    bool isExtern = keyword.text == "extern";
    Type *returnType = parseType();
    if (!at(TokenKind::Global))
        fail("fonksiyon adı (@ad) bekleniyor");
    Token nameToken = next();
    expectPunctuation("(");
    std::vector<Type *> parameters;
    std::vector<std::string> names;
    if (!atPunctuation(")"))
        do {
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
        fail(nameToken, "@" + nameToken.text + " iki kez tanımlandı");
    Function *function =
        isExtern ? builder_.declareExternFunction(nameToken.text, returnType, parameters, names)
                 : builder_.declareFunction(nameToken.text, returnType, parameters, names);
    builder_.setLocation(function, location);
    function->textLine = keyword.line;
    return function;
}

// ---------------------------------------------------------------- bloklar

Block *HeavyIrParser::blockNamed(const Token &name) {
    blockFirstUse_.emplace(name.text,
                           name); // yalnız ilk başvuru: "tanımsız blok" hatası oraya işaret eder
    return builder_.declareBlock(name.text);
}

Block *HeavyIrParser::blockReference() {
    if (!at(TokenKind::Identifier))
        fail("blok adı bekleniyor, '" + describe(current()) + "' bulundu");
    return blockNamed(next());
}

// `name {` satırı (iki token zaten tüketildi): entry'yi yeniden açmayı ve çift tanımı reddeder
void HeavyIrParser::parseBlockHeader(const Token &name, Block *entry, BodyState &state) {
    Block *block = blockNamed(name);
    if (block == entry) {
        if (state.seenBlock || !entry->insts.empty())
            fail(name, "'entry' bloğu zaten var");
    } else {
        if (builder_.isPlaced(block))
            fail(name, "blok '" + name.text + "' iki kez tanımlandı");
        builder_.placeBlock(block);
    }
    block->textLine = name.line;
    block->textCol = name.column;
    builder_.setInsertionBlock(block);
    state.inBlock = state.seenBlock = true;
    expectEndOfLine();
}

// ---------------------------------------------------------------- $değişkenler

void HeavyIrParser::parseVariable() {
    Token keyword = next();
    Type *type = parseType();
    if (!at(TokenKind::Variable))
        fail("değişken adı ($ad) bekleniyor");
    Token nameToken = next();
    if (builder_.findVariable(nameToken.text))
        fail(nameToken, "$" + nameToken.text + " iki kez bildirildi");
    if (!atPunctuation("="))
        fail(nameToken, "$" + nameToken.text + " başlangıç değeri zorunlu ('var T $" +
                            nameToken.text + " = ...') (geç başlatma için '= uninit' yazın)");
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

// +1 sahipli komut, string literal, %parametre veya sabit
Var *HeavyIrParser::parseVariableInitializer(Type *type, const Token &nameToken) {
    Token first = current();
    Op opcode;
    if (at(TokenKind::Identifier) && lookupOpcode(first.text, opcode)) {
        ++position_;
        builder_.setInsertionInitializers();
        Instruction *initializer = parseBody(opcode, first.text, first, "");
        initializer->textLine = first.line;
        initializer->textCol = first.column;
        builder_.setInsertionBlock(
            builder_.entryBlock()); // 'var' bildirimleri entry'den önce gelir
        return builder_.declareVariableFrom(type, nameToken.text, initializer);
    }
    Value *init = nullptr;
    if (at(TokenKind::String)) {
        init = builder_.constString(next().text);
    } else if (at(TokenKind::Local)) {
        ++position_;
        auto found = locals_.find(first.text);
        if (found == locals_.end() || found->second->vkind != ValueKind::Param)
            fail(first, "başlangıç değeri olarak sadece %parametre kullanılabilir");
        init = found->second;
    } else if (atValue() && !at(TokenKind::Variable)) {
        init = constant(next(), type);
    } else {
        fail("başlangıç değeri sabit, %parametre veya \"string\" olmalı");
    }
    return builder_.declareVariable(type, nameToken.text, init);
}

// ---------------------------------------------------------------- fonksiyon gövdesi

void HeavyIrParser::parseFunction() {
    bool isExtern = atIdentifier("extern");
    Function *function = parseFunctionHeader(false);
    if (isExtern) {
        if (atPunctuation("{"))
            fail("extern fonksiyon gövde alamaz");
        return;
    }
    function_ = function;
    builder_.beginFunction(function); // entry bloğunu açar ve ekleme noktası yapar
    locals_.clear();
    blockFirstUse_.clear();
    fixups_.clear();
    for (auto &parameter : function->params)
        if (!parameter->name.empty()) {
            if (locals_.count(parameter->name))
                fail("parametre adı %" + parameter->name + " tekrarlanıyor");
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
        fail(blockFirstUse_[block->name], "tanımsız blok '" + block->name + "'");
    builder_.endFunction();
    function_ = nullptr;
}

// Gövdede bir öğe (var, blok başlığı, komut veya kapanış) ayrıştırır; gövde kapandıysa false
bool HeavyIrParser::parseBodyItem(const Token &open, Block *entry, BodyState &state) {
    skipNewlines();
    if (at(TokenKind::EndOfFile))
        fail(open, "fonksiyon gövdesi kapanmadı");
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
            fail("'var' bildirimleri fonksiyonun başında olmalı");
        parseVariable();
        expectEndOfLine();
        return true;
    }
    if (at(TokenKind::Identifier) && peekPunctuation("{")) {
        Token name = current();
        if (state.inBlock)
            fail(name, "bloklar iç içe olamaz");
        position_ += 2;
        parseBlockHeader(name, entry, state);
        return true;
    }
    if (state.seenBlock && !state.inBlock)
        fail("bloklar arasında komut olamaz (bir blok içine yazın)");
    parseInstruction();
    state.seenInstruction = true;
    expectEndOfLine();
    return true;
}

// Sonradan tanımlanan %geçiciler: kullanımları şimdi doldurulur (yoksa hata)
void HeavyIrParser::resolveForwardOperands() {
    for (const Fixup &fixup : fixups_) {
        auto found = locals_.find(fixup.token.text);
        if (found == locals_.end())
            fail(fixup.token, "tanımsız değer %" + fixup.token.text);
        builder_.replaceOperand(fixup.instruction, fixup.index, found->second);
    }
}

} // namespace saqut::hir::detail
