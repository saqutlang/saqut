// The .hir parser: calls, stack references, function tables and branches.
#include "heavyir/HeavyIrParser.h"

namespace saqut::hir::detail {

Instruction *HeavyIrParser::buildCallLike(Op op, const std::string &name) {
    Type *type = parseType();
    if (op == Op::FnRef) {
        if (!at(TokenKind::Global))
            fail("expected a function name (@name)");
        Token functionToken = next();
        Function *callee = builder_.findFunction(functionToken.text);
        if (!callee)
            fail(functionToken, "undefined function @" + functionToken.text);
        return builder_.functionReference(type, callee, name);
    }
    Function *callee = nullptr;
    bool indirect = false;
    std::string runtimeSymbol;
    if (op == Op::CallRuntime) {
        if (!at(TokenKind::Global))
            fail("expected a runtime symbol (@name)");
        runtimeSymbol = next().text;
    } else if (at(TokenKind::Global)) {
        Token functionToken = next();
        callee = builder_.findFunction(functionToken.text);
        if (!callee)
            fail(functionToken, "undefined function @" + functionToken.text);
    } else if (at(TokenKind::Local) || at(TokenKind::Variable)) {
        indirect = true;
        operand(nullptr); // only a %temporary/$variable: no constant is read, no type is needed
    } else {
        fail("expected a @function or a function pointer to call");
    }
    expectPunctuation("(");
    if (!atPunctuation(")"))
        do
            typedOperand();
        while (acceptPunctuation(","));
    expectPunctuation(")");
    if (op == Op::CallRuntime)
        return builder_.callRuntime(type, runtimeSymbol, operands_, name);
    if (!indirect)
        return builder_.call(type, callee, operands_, name);
    std::vector<Value *> arguments(operands_.begin() + 1, operands_.end());
    return builder_.callIndirect(type, operands_[0], arguments, name);
}

// var_ref T $x | ref_load T %r | ref_store T %r, v | bind fn(stackref<E>, ...) -> R %f, %env |
// call_bound R %b(T a, ...)
Instruction *HeavyIrParser::buildStackReference(Op op, const std::string &name) {
    Token typeToken = current();
    Type *type = parseType();
    if (op == Op::VarRef) {
        operand(type);
        return builder_.varRef(type, operands_[0], name);
    }
    if (op == Op::RefLoad || op == Op::RefStore) {
        operand(builder_.stackRefType(type));
        if (op == Op::RefLoad)
            return builder_.refLoad(type, operands_[0], name);
        expectPunctuation(",");
        operand(type);
        return builder_.refStore(type, operands_[0], operands_[1]);
    }
    if (op == Op::Bind) {
        if (!type->isFn() || type->params.empty() || !type->params[0]->isStackRef())
            fail(typeToken, "bind needs a function type whose first parameter is the environment: "
                            "fn(stackref<E>, ...) -> R");
        operand(type);
        expectPunctuation(",");
        operand(type->params[0]->elem);
        return builder_.bind(type, operands_[0], operands_[1], name);
    }
    if (!at(TokenKind::Local) && !at(TokenKind::Variable))
        fail("expected the bound function to call (%name)");
    operand(nullptr);
    expectPunctuation("(");
    if (!atPunctuation(")"))
        do
            typedOperand();
        while (acceptPunctuation(","));
    expectPunctuation(")");
    std::vector<Value *> arguments(operands_.begin() + 1, operands_.end());
    return builder_.callBound(type, operands_[0], arguments, name);
}

// obj_view T %x | anyobj_from Table %x | call_table R Table.slot %x(T a, ...)
Instruction *HeavyIrParser::buildTableOperation(Op op, const std::string &name) {
    if (op == Op::ObjView) {
        Type *target = parseType();
        operand(nullptr);
        return builder_.objView(target, operands_[0], name);
    }
    if (op == Op::AnyObjFrom) {
        FnTable *table = tableReference();
        operand(nullptr);
        return builder_.anyObjectFrom(table, operands_[0], name);
    }
    Type *returnType = parseType();
    Token slotToken = current();
    std::string qualified = expectIdentifierName();
    size_t dot = qualified.rfind('.');
    FnTable *table =
        dot == std::string::npos ? nullptr : builder_.findFunctionTable(qualified.substr(0, dot));
    if (!table)
        fail(slotToken, "expected Table.slot, found '" + qualified + "'");
    int slot = table->slotIndex(qualified.substr(dot + 1));
    if (slot < 0)
        fail(slotToken,
             "function table " + table->name + " has no slot '" + qualified.substr(dot + 1) + "'");
    if (!at(TokenKind::Local) && !at(TokenKind::Variable))
        fail("expected the receiver (%name)");
    operand(nullptr);
    expectPunctuation("(");
    if (!atPunctuation(")"))
        do
            typedOperand();
        while (acceptPunctuation(","));
    expectPunctuation(")");
    std::vector<Value *> arguments(operands_.begin() + 1, operands_.end());
    return builder_.callTable(returnType, table, slot, operands_[0], arguments, name);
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
