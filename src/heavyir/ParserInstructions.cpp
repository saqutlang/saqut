// .hir ayrıştırıcısı: komutlar. Her komut metindeki sırayla okunup Builder işleviyle üretilir;
// operandlar operands_'ta toplanır (Builder operand sırası = metin sırası). Sahiplik kuralları:
// docs/heavyir-ownership.md.
#include "heavyir/HeavyIrParser.h"

namespace saqut::hir::detail {

// Metindeki komut adı -> Op. `br` hem br hem condbr'ı, `call` hem call hem call_indirect'i kapsar
bool HeavyIrParser::lookupOpcode(const std::string &text, Op &op) {
    for (unsigned i = 0; i < OP_COUNT; ++i) {
        auto candidate = (Op)i;
        if (candidate == Op::CondBr || candidate == Op::CallIndirect)
            continue;
        if (text == opName(candidate)) {
            op = candidate;
            return true;
        }
    }
    return false;
}

int HeavyIrParser::fieldReference(TypeDef *definition) {
    Token token = current();
    std::string name = expectIdentifierName();
    int field = definition->fieldIndex(name);
    if (field < 0)
        fail(token, definition->name + " tipinde '" + name + "' alanı yok");
    return field;
}

TypeDef *HeavyIrParser::definitionOf(Type *type, const Token &where) {
    if (!type->def)
        fail(where, type->str() + " alanları olan bir struct/obj değil");
    return type->def;
}

void HeavyIrParser::parseInstruction() {
    const Token statement = current();
    Token result;
    bool toVariable = false;
    if ((at(TokenKind::Local) || at(TokenKind::Variable)) && peekPunctuation("=")) {
        result = next();
        toVariable = result.kind == TokenKind::Variable;
        ++position_;
    }
    Token opToken = current();
    std::string keyword = expectIdentifierName();
    Op op;
    if (!lookupOpcode(keyword, op))
        fail(opToken, "bilinmeyen komut '" + keyword + "'");
    Var *destination = toVariable ? variableReference(result)
                                  : nullptr; // gövdeden önce: tanımsız $değişken hatası önce gelir
    Instruction *instruction = parseBody(op, keyword, opToken, toVariable ? "" : result.text);
    instruction->textLine = statement.line;
    instruction->textCol = statement.column;
    if (destination)
        builder_.assignTo(instruction, destination);
    if (atLocation())
        builder_.setLocation(instruction, parseLocation());

    bool callLike = instruction->op == Op::Call || instruction->op == Op::CallIndirect;
    if (result.text.empty() && !instruction->type->isVoid() && !callLike)
        fail(statement,
             keyword + " bir değer üretir; sonucu '%ad = ...' veya '$ad = ...' ile alınmalı");
    if (!result.text.empty() && !toVariable) {
        if (instruction->type->isVoid())
            fail(result, keyword + " değer üretmiyor, %" + result.text + " atanamaz");
        if (locals_.count(result.text))
            fail(result, "%" + result.text + " iki kez tanımlandı");
        locals_[result.text] = instruction;
    }
}

// Komutun "<op> ..." kısmını okuyup Builder ile üretir (sonuç ataması ve konum hariç). Tanımsız
// %geçici başvuruları üretimden sonra düzeltme listesine (fixups_) girer.
Instruction *HeavyIrParser::parseBody(Op op, const std::string &keyword, const Token &opToken,
                                      const std::string &name) {
    operands_.clear();
    pendingOperands_.clear();
    Instruction *instruction = buildInstruction(op, keyword, opToken, name);
    for (auto &[index, token] : pendingOperands_)
        fixups_.push_back({instruction, index, token});
    return instruction;
}

// Aritmetik, mantık, karşılaştırma ve tekli komutlar (Neg/Not sıralamada ikili komutların arasında
// durur)
static bool isArithmeticOpcode(Op op) {
    switch (op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::Div:
    case Op::Rem:
    case Op::AddWrap:
    case Op::SubWrap:
    case Op::MulWrap:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::Shr:
    case Op::Eq:
    case Op::Ne:
    case Op::Lt:
    case Op::Le:
    case Op::Gt:
    case Op::Ge:
    case Op::Neg:
    case Op::Not:
        return true;
    default:
        return false;
    }
}

Instruction *HeavyIrParser::buildInstruction(Op op, const std::string &keyword,
                                             const Token &opToken, const std::string &name) {
    if (isArithmeticOpcode(op))
        return buildArithmetic(op, name);
    switch (op) {
    case Op::Conv:
    case Op::Copy:
    case Op::Select:
        return buildValueOperation(op, name);
    case Op::StructNew:
    case Op::ObjNew:
        return buildNew(op, name);
    case Op::FieldGet:
    case Op::FieldSet:
        return buildFieldAccess(op, name);
    case Op::StringConst:
    case Op::StringLen:
    case Op::StringConcat:
    case Op::StringEq:
    case Op::StringGet:
        return buildString(op, name);
    case Op::ArrayNew:
    case Op::ArrayNewZero:
    case Op::ArrayLen:
    case Op::ArrayGet:
    case Op::ArraySet:
    case Op::ArrayPush:
        return buildArray(op, name);
    case Op::OptNone:
    case Op::OptSome:
    case Op::OptIs:
    case Op::OptUnwrap:
        return buildOptional(op, name);
    case Op::Retain:
    case Op::Release:
    case Op::Init:
        return buildReferenceCounting(op);
    case Op::FnRef:
    case Op::Call:
        return buildCallLike(op, name);
    case Op::Br:
        return buildBranch();
    case Op::Ret:
        return buildReturn();
    case Op::Unreachable:
        return builder_.unreachable();
    default:
        fail(opToken, "'" + keyword + "' burada kullanılamaz");
    }
}

Instruction *HeavyIrParser::buildReturn() {
    Type *type = parseType();
    if (type->isVoid())
        return builder_.retVoid();
    operand(type);
    return builder_.ret(operands_[0]);
}

// Aritmetik, karşılaştırma ve tekli komutlar: `<op> T a, b` / `<op> T a`
Instruction *HeavyIrParser::buildArithmetic(Op op, const std::string &name) {
    Type *type = parseType();
    operand(type);
    if (op == Op::Neg || op == Op::Not)
        return builder_.unary(op, type, operands_[0], name);
    expectPunctuation(",");
    operand(type);
    if (op >= Op::Eq && op <= Op::Ge)
        return builder_.compare(op, type, operands_[0], operands_[1], name);
    return builder_.binary(op, type, operands_[0], operands_[1], name);
}

Instruction *HeavyIrParser::buildValueOperation(Op op, const std::string &name) {
    Type *type = parseType();
    if (op == Op::Copy) {
        operand(type);
        return builder_.copy(type, operands_[0], name);
    }
    if (op == Op::Conv) {
        operand(type);
        expectIdentifier("to");
        Type *target = parseType();
        return builder_.conv(type, operands_[0], target, name);
    }
    operand(builder_.boolType()); // select T cond, a, b
    expectPunctuation(",");
    operand(type);
    expectPunctuation(",");
    operand(type);
    return builder_.select(type, operands_[0], operands_[1], operands_[2], name);
}

Instruction *HeavyIrParser::buildNew(Op op, const std::string &name) {
    Token typeToken = current();
    Type *type = parseType();
    TypeDef *definition = definitionOf(type, typeToken);
    std::vector<int> fieldOrder;
    expectPunctuation("{");
    if (!atPunctuation("}"))
        do {
            fieldOrder.push_back(fieldReference(definition));
            expectPunctuation(":");
            typedOperand();
        } while (acceptPunctuation(","));
    expectPunctuation("}");
    std::vector<FieldValue> fields;
    for (size_t i = 0; i < fieldOrder.size(); ++i)
        fields.push_back({fieldOrder[i], operands_[i]});
    return op == Op::StructNew ? builder_.structNew(type, fields, name)
                               : builder_.objNew(type, fields, name);
}

Instruction *HeavyIrParser::buildFieldAccess(Op op, const std::string &name) {
    Token typeToken = current();
    Type *type = parseType();
    TypeDef *definition = definitionOf(type, typeToken);
    operand(type);
    expectPunctuation(",");
    int field = fieldReference(definition);
    if (op == Op::FieldGet)
        return builder_.fieldGet(type, operands_[0], field, name);
    expectPunctuation(",");
    typedOperand();
    return builder_.fieldSet(type, operands_[0], field, operands_[1]);
}

Instruction *HeavyIrParser::buildString(Op op, const std::string &name) {
    Type *text = builder_.stringType();
    if (op == Op::StringConst) {
        if (!at(TokenKind::String))
            fail("string literal (\"...\") bekleniyor");
        return builder_.stringConst(next().text, name);
    }
    operand(text);
    if (op == Op::StringLen)
        return builder_.stringLen(operands_[0], name);
    expectPunctuation(",");
    if (op == Op::StringGet) {
        operand(builder_.intType(64, true));
        return builder_.stringGet(operands_[0], operands_[1], name);
    }
    operand(text);
    return op == Op::StringConcat ? builder_.stringConcat(operands_[0], operands_[1], name)
                                  : builder_.stringEq(operands_[0], operands_[1], name);
}

Instruction *HeavyIrParser::buildArray(Op op, const std::string &name) {
    Type *element = parseType();
    Type *i64 = builder_.intType(64, true);
    if (op == Op::ArrayNew || op == Op::ArrayNewZero) {
        operand(i64);
        return op == Op::ArrayNew ? builder_.arrayNew(element, operands_[0], name)
                                  : builder_.arrayNewZero(element, operands_[0], name);
    }
    operand(builder_.arrayType(element));
    if (op == Op::ArrayLen)
        return builder_.arrayLen(element, operands_[0], name);
    expectPunctuation(",");
    if (op == Op::ArrayPush) {
        operand(element);
        return builder_.arrayPush(element, operands_[0], operands_[1]);
    }
    operand(i64);
    if (op == Op::ArrayGet)
        return builder_.arrayGet(element, operands_[0], operands_[1], name);
    expectPunctuation(",");
    operand(element);
    return builder_.arraySet(element, operands_[0], operands_[1], operands_[2]);
}

Instruction *HeavyIrParser::buildOptional(Op op, const std::string &name) {
    Type *inner = parseType();
    if (op == Op::OptNone)
        return builder_.optNone(inner, name);
    if (op == Op::OptSome) {
        operand(inner);
        return builder_.optSome(inner, operands_[0], name);
    }
    operand(builder_.optType(inner));
    return op == Op::OptIs ? builder_.optIs(inner, operands_[0], name)
                           : builder_.optUnwrap(inner, operands_[0], name);
}

// retain/release T v  ve  init T $x, v
Instruction *HeavyIrParser::buildReferenceCounting(Op op) {
    Type *type = parseType();
    operand(type);
    if (op == Op::Retain)
        return builder_.retain(type, operands_[0]);
    if (op == Op::Release)
        return builder_.release(type, operands_[0]);
    expectPunctuation(",");
    operand(type);
    return builder_.init(type, operands_[0],
                         operands_[1]); // operands_[0] $değişken değilse verify() yakalar
}

Instruction *HeavyIrParser::buildCallLike(Op op, const std::string &name) {
    Type *type = parseType();
    if (op == Op::FnRef) {
        if (!at(TokenKind::Global))
            fail("fonksiyon adı (@ad) bekleniyor");
        Token functionToken = next();
        Function *callee = builder_.findFunction(functionToken.text);
        if (!callee)
            fail(functionToken, "tanımsız fonksiyon @" + functionToken.text);
        return builder_.functionReference(type, callee, name);
    }
    Function *callee = nullptr;
    bool indirect = false;
    if (at(TokenKind::Global)) {
        Token functionToken = next();
        callee = builder_.findFunction(functionToken.text);
        if (!callee)
            fail(functionToken, "tanımsız fonksiyon @" + functionToken.text);
    } else if (at(TokenKind::Local) || at(TokenKind::Variable)) {
        indirect = true;
        operand(nullptr); // yalnız %geçici/$değişken: sabit okunmaz, tip gerekmez
    } else {
        fail("çağrılacak @fonksiyon veya fonksiyon pointer'ı bekleniyor");
    }
    expectPunctuation("(");
    if (!atPunctuation(")"))
        do
            typedOperand();
        while (acceptPunctuation(","));
    expectPunctuation(")");
    if (!indirect)
        return builder_.call(type, callee, operands_, name);
    std::vector<Value *> arguments(operands_.begin() + 1, operands_.end());
    return builder_.callIndirect(type, operands_[0], arguments, name);
}

Instruction *HeavyIrParser::buildBranch() {
    if (at(TokenKind::Identifier) && !peekPunctuation("?") && !atValue())
        return builder_.br(blockReference());
    operand(builder_.boolType());
    expectPunctuation("?");
    Block *whenTrue = blockReference();
    expectPunctuation(":");
    Block *whenFalse = blockReference();
    return builder_.condBr(operands_[0], whenTrue, whenFalse);
}

} // namespace saqut::hir::detail
