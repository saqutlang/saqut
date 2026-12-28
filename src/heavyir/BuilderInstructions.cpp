// HeavyIR Builder: instruction production (structure and definitions are in Builder.cpp). The
// operand order of each instruction is the order in the text; result types match the
// docs/heavyir-ownership.md table. Operands are not read (nullptr is allowed).
#include "heavyir/Builder.h"
#include "heavyir/BuilderMutation.h"

#include <algorithm>
#include <stdexcept>

namespace saqut::hir {

// ---------------------------------------------------------------- shared production

Instruction *Builder::emit(Op op, Type *type, Type *aux, std::vector<Value *> operands,
                           const std::string &name) {
    requireOpenFunction("instruction production");
    auto owned = std::make_unique<Instruction>(op, type);
    Instruction *instruction = owned.get();
    instruction->aux = aux;
    instruction->ops = std::move(operands);
    if (builderMutation() != 6)
        instruction->loc = currentLocation_;
    if (!name.empty() && !type->isVoid())
        instruction->name = name;
    if (insertInitializers_ && builderMutation() != 7) {
        function_->initInsts.push_back(std::move(owned));
        return instruction;
    }
    if (!block_)
        throw std::logic_error("Builder: no insertion point (setInsertionBlock)");
    instruction->parent = block_;
    block_->insts.push_back(std::move(owned));
    return instruction;
}

Instruction *Builder::assignTo(Instruction *instruction, Var *variable) {
    instruction->dest = variable;
    if (builderMutation() != 4)
        instruction->name.clear();
    return instruction;
}

void Builder::replaceOperand(Instruction *instruction, size_t index, Value *value) {
    if (index >= instruction->ops.size())
        throw std::logic_error("Builder: operand index " + std::to_string(index) +
                               ", the instruction has " + std::to_string(instruction->ops.size()) +
                               " operand var");
    if (builderMutation() != 14)
        instruction->ops[index] = value;
}

// ---------------------------------------------------------------- arithmetic and comparison

// Neg and Not sit in the middle of the binary ranges; that is why an explicit list is used instead
// of a range
static bool isBinaryArithmetic(Op op) {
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
        return true;
    default:
        return false;
    }
}

Instruction *Builder::binary(Op op, Type *type, Value *left, Value *right,
                             const std::string &name) {
    if (builderMutation() != 13 && !isBinaryArithmetic(op))
        throw std::logic_error(std::string("Builder::binary: '") + opName(op) +
                               " is not a binary arithmetic instruction");
    return emit(op, type, type, {left, right}, name);
}

Instruction *Builder::unary(Op op, Type *type, Value *operand, const std::string &name) {
    if (op != Op::Neg && op != Op::Not)
        throw std::logic_error(std::string("Builder::unary: '") + opName(op) +
                               " is not a unary instruction");
    return emit(op, type, type, {operand}, name);
}

Instruction *Builder::compare(Op op, Type *operandType, Value *left, Value *right,
                              const std::string &name) {
    if (op < Op::Eq || op > Op::Ge)
        throw std::logic_error(std::string("Builder::compare: '") + opName(op) +
                               " is not a comparison");
    if (builderMutation() == 1)
        std::swap(left, right);
    return emit(op, boolType(), operandType, {left, right}, name);
}

Instruction *Builder::conv(Type *from, Value *value, Type *to, const std::string &name) {
    return emit(Op::Conv, to, from, {value}, name);
}

Instruction *Builder::convWrap(Type *from, Value *value, Type *to, const std::string &name) {
    return emit(Op::ConvWrap, to, from, {value}, name);
}

Instruction *Builder::copy(Type *type, Value *value, const std::string &name) {
    return emit(Op::Copy, type, type, {value}, name);
}

Instruction *Builder::select(Type *type, Value *condition, Value *whenTrue, Value *whenFalse,
                             const std::string &name) {
    return emit(Op::Select, type, type, {condition, whenTrue, whenFalse}, name);
}

// ---------------------------------------------------------------- struct / obj

Instruction *Builder::emitNew(Op op, Type *type, const std::vector<FieldValue> &fields,
                              const std::string &name) {
    std::vector<Value *> operands;
    for (const FieldValue &field : fields)
        operands.push_back(field.value);
    Instruction *instruction = emit(op, type, type, std::move(operands), name);
    for (const FieldValue &field : fields)
        if (builderMutation() != 2)
            instruction->fieldOrder.push_back(field.field);
    return instruction;
}

Instruction *Builder::structNew(Type *type, const std::vector<FieldValue> &fields,
                                const std::string &name) {
    return emitNew(Op::StructNew, type, fields, name);
}

Instruction *Builder::objNew(Type *type, const std::vector<FieldValue> &fields,
                             const std::string &name) {
    return emitNew(Op::ObjNew, type, fields, name);
}

Instruction *Builder::fieldGet(Type *container, Value *object, int field, const std::string &name) {
    if (!container || !container->def || field < 0 ||
        (size_t)field >= container->def->fields.size())
        throw std::logic_error("Builder::fieldGet: field " + std::to_string(field) + ": type " +
                               (container ? container->str() : std::string("(none)")) +
                               " has no field definition");
    Instruction *instruction =
        emit(Op::FieldGet, container->def->fields[builderMutation() == 8 ? 0 : field].type,
             container, {object}, name);
    instruction->field = field;
    return instruction;
}

Instruction *Builder::fieldSet(Type *container, Value *object, int field, Value *value) {
    Instruction *instruction = emit(Op::FieldSet, voidType(), container, {object, value});
    instruction->field = field;
    return instruction;
}

// ---------------------------------------------------------------- global

Instruction *Builder::globalLoad(GlobalVariable *global, const std::string &name) {
    if (!global)
        throw std::logic_error("Builder::globalLoad: the global is missing");
    Instruction *instruction = emit(Op::GlobalLoad, global->type, global->type, {}, name);
    instruction->global = global;
    return instruction;
}

Instruction *Builder::globalStore(GlobalVariable *global, Value *value) {
    if (!global)
        throw std::logic_error("Builder::globalStore: the global is missing");
    Instruction *instruction = emit(Op::GlobalStore, voidType(), global->type, {value});
    instruction->global = global;
    return instruction;
}

// ---------------------------------------------------------------- string

Instruction *Builder::stringConst(const std::string &text, const std::string &name) {
    Instruction *instruction = emit(Op::StringConst, stringType(), nullptr, {}, name);
    instruction->str = text;
    return instruction;
}

Instruction *Builder::bytesFind(Value *source, Value *byte, Value *from, const std::string &name) {
    return emit(Op::BytesFind, types().i64(), nullptr, {source, byte, from}, name);
}

Instruction *Builder::stringLetters(Value *string, const std::string &name) {
    return emit(Op::StringLetters, types().i64(), nullptr, {string}, name);
}

Instruction *Builder::stringSetLetters(Value *string, Value *count) {
    return emit(Op::StringSetLetters, voidType(), nullptr, {string, count});
}

Instruction *Builder::stringLen(Value *string, const std::string &name) {
    return emit(Op::StringLen, types().i64(), nullptr, {string}, name);
}

Instruction *Builder::stringConcat(Value *left, Value *right, const std::string &name) {
    return emit(Op::StringConcat, stringType(), nullptr, {left, right}, name);
}

Instruction *Builder::stringEq(Value *left, Value *right, const std::string &name) {
    return emit(Op::StringEq, boolType(), nullptr, {left, right}, name);
}

Instruction *Builder::stringGet(Value *string, Value *index, const std::string &name) {
    return emit(Op::StringGet, intType(8, false), nullptr, {string, index}, name);
}

Instruction *Builder::stringGetUnchecked(Value *string, Value *index, const std::string &name) {
    return emit(Op::StringGetUnchecked, intType(8, false), nullptr, {string, index}, name);
}

Instruction *Builder::stringNew(Value *length, const std::string &name) {
    return emit(Op::StringNew, stringType(), nullptr, {length}, name);
}

Instruction *Builder::stringNewUninit(Value *length, const std::string &name) {
    return emit(Op::StringNewUninit, stringType(), nullptr, {length}, name);
}

Instruction *Builder::stringSetUnchecked(Value *string, Value *index, Value *byte) {
    return emit(Op::StringSetUnchecked, voidType(), nullptr, {string, index, byte});
}

Instruction *Builder::bytesCopy(Value *destination, Value *destinationFrom, Value *source,
                                Value *from, Value *count) {
    return emit(Op::BytesCopy, voidType(), nullptr, {destination, destinationFrom, source, from, count});
}

// ---------------------------------------------------------------- array

Instruction *Builder::arrayNew(Type *element, Value *count, const std::string &name) {
    return emit(Op::ArrayNew, arrayType(element), element, {count}, name);
}

Instruction *Builder::arrayNewZero(Type *element, Value *count, const std::string &name) {
    return emit(Op::ArrayNewZero, arrayType(element), element, {count}, name);
}

Instruction *Builder::arrayNewUninit(Type *element, Value *count, const std::string &name) {
    return emit(Op::ArrayNewUninit, arrayType(element), element, {count}, name);
}

Instruction *Builder::arrayLen(Type *element, Value *array, const std::string &name) {
    return emit(Op::ArrayLen, types().i64(), element, {array}, name);
}

Instruction *Builder::arrayGet(Type *element, Value *array, Value *index, const std::string &name) {
    return emit(Op::ArrayGet, element, element, {array, index}, name);
}

Instruction *Builder::arrayGetUnchecked(Type *element, Value *array, Value *index,
                                        const std::string &name) {
    return emit(Op::ArrayGetUnchecked, element, element, {array, index}, name);
}

Instruction *Builder::arraySet(Type *element, Value *array, Value *index, Value *value) {
    return emit(Op::ArraySet, voidType(), element, {array, index, value});
}

Instruction *Builder::arraySetUnchecked(Type *element, Value *array, Value *index, Value *value) {
    return emit(Op::ArraySetUnchecked, voidType(), element, {array, index, value});
}

Instruction *Builder::arrayPop(Type *element, Value *array) {
    return emit(Op::ArrayPop, voidType(), element, {array});
}

Instruction *Builder::arrayReserve(Type *element, Value *array, Value *capacity) {
    return emit(Op::ArrayReserve, voidType(), element, {array, capacity});
}

Instruction *Builder::arrayFill(Type *element, Value *array, Value *index, Value *value) {
    return emit(Op::ArrayFill, voidType(), element, {array, index, value});
}

Instruction *Builder::arraySetLen(Type *element, Value *array, Value *length) {
    return emit(Op::ArraySetLen, voidType(), element, {array, length});
}

Instruction *Builder::arrayPushReserved(Type *element, Value *array, Value *value) {
    return emit(Op::ArrayPushReserved, voidType(), element, {array, value});
}

Instruction *Builder::arrayPush(Type *element, Value *array, Value *value) {
    return emit(Op::ArrayPush, voidType(), element, {array, value});
}

// ---------------------------------------------------------------- opt

Instruction *Builder::optNone(Type *inner, const std::string &name) {
    return emit(Op::OptNone, optType(inner), inner, {}, name);
}

Instruction *Builder::optSome(Type *inner, Value *value, const std::string &name) {
    return emit(Op::OptSome, optType(inner), inner, {value}, name);
}

Instruction *Builder::optIs(Type *inner, Value *optional, const std::string &name) {
    return emit(Op::OptIs, boolType(), inner, {optional}, name);
}

Instruction *Builder::optUnwrap(Type *inner, Value *optional, const std::string &name) {
    return emit(Op::OptUnwrap, inner, inner, {optional}, name);
}

// ---------------------------------------------------------------- RC

Instruction *Builder::retain(Type *type, Value *value, Value *stamp) {
    return emit(Op::Retain, voidType(), type, stamp ? std::vector<Value *>{value, stamp} : std::vector<Value *>{value});
}

Instruction *Builder::release(Type *type, Value *value, Value *stamp) {
    return emit(Op::Release, voidType(), type, stamp ? std::vector<Value *>{value, stamp} : std::vector<Value *>{value});
}

Instruction *Builder::init(Type *type, Value *variable, Value *value) {
    return emit(Op::Init, voidType(), type, {variable, value});
}

// ---------------------------------------------------------------- calls

Instruction *Builder::functionReference(Function *callee, const std::string &name) {
    return functionReference(builderMutation() == 11 ? callee->retType : callee->fnType(), callee,
                             name);
}

Instruction *Builder::functionReference(Type *writtenType, Function *callee,
                                        const std::string &name) {
    Instruction *instruction = emit(Op::FnRef, writtenType, nullptr, {}, name);
    instruction->callee = callee;
    return instruction;
}

Instruction *Builder::emitCall(Op op, Type *returnType, Function *callee,
                               std::vector<Value *> operands, const std::string &name) {
    Instruction *instruction = emit(op, returnType, nullptr, std::move(operands), name);
    instruction->callee = callee;
    return instruction;
}

Instruction *Builder::call(Function *callee, const std::vector<Value *> &arguments,
                           const std::string &name) {
    return call(callee->retType, callee, arguments, name);
}

Instruction *Builder::call(Type *returnType, Function *callee,
                           const std::vector<Value *> &arguments, const std::string &name) {
    return emitCall(Op::Call, returnType, callee, arguments, name);
}

Instruction *Builder::callRuntime(Type *returnType, const std::string &symbol,
                                  const std::vector<Value *> &arguments, const std::string &name) {
    Instruction *call = emit(Op::CallRuntime, returnType, nullptr, arguments, name);
    call->str = symbol;
    return call;
}

Instruction *Builder::callIndirect(Type *returnType, Value *function,
                                   const std::vector<Value *> &arguments, const std::string &name) {
    std::vector<Value *> operands{function};
    operands.insert(operands.end(), arguments.begin(), arguments.end());
    if (builderMutation() == 10)
        std::rotate(operands.begin(), operands.begin() + 1, operands.end());
    return emitCall(Op::CallIndirect, returnType, nullptr, std::move(operands), name);
}

// ---------------------------------------------------------------- stack references

Instruction *Builder::varRef(Type *type, Value *variable, const std::string &name) {
    return emit(Op::VarRef, stackRefType(type), type, {variable}, name);
}

Instruction *Builder::refLoad(Type *type, Value *reference, const std::string &name) {
    return emit(Op::RefLoad, type, type, {reference}, name);
}

Instruction *Builder::refStore(Type *type, Value *reference, Value *value) {
    return emit(Op::RefStore, voidType(), type, {reference, value});
}

Instruction *Builder::bind(Type *functionType, Value *function, Value *environment,
                           const std::string &name) {
    if (!functionType->isFn() || functionType->params.empty())
        throw std::logic_error("Builder::bind: the function type has no environment parameter");
    std::vector<Type *> rest(functionType->params.begin() + 1, functionType->params.end());
    return emit(Op::Bind, boundType(functionType->elem, rest), functionType,
                {function, environment}, name);
}

Instruction *Builder::callBound(Type *returnType, Value *bound,
                                const std::vector<Value *> &arguments, const std::string &name) {
    std::vector<Value *> operands{bound};
    operands.insert(operands.end(), arguments.begin(), arguments.end());
    return emit(Op::CallBound, returnType, nullptr, std::move(operands), name);
}

// ---------------------------------------------------------------- layout prefixes and function
// tables

Instruction *Builder::weakNew(Type *target, Value *object, const std::string &name) {
    return emit(Op::WeakNew, module_.types.weakBoxDef(target->def)->type, target, {object}, name);
}

Instruction *Builder::weakGet(Type *target, Value *box, const std::string &name) {
    return emit(Op::WeakGet, optType(target), target, {box}, name);
}

Instruction *Builder::refBits(Type *type, Value *reference, const std::string &name) {
    return emit(Op::RefBits, intType(64, true), type, {reference}, name);
}

Instruction *Builder::bitsRef(Type *type, Value *bits, const std::string &name) {
    return emit(Op::BitsRef, type, type, {bits}, name);
}

Instruction *Builder::objView(Type *target, Value *object, const std::string &name) {
    return emit(Op::ObjView, target, target, {object}, name);
}

Instruction *Builder::anyObjectFrom(FnTable *table, Value *object, const std::string &name) {
    Instruction *instruction = emit(Op::AnyObjFrom, anyObjectType(table), nullptr, {object}, name);
    instruction->table = table;
    return instruction;
}

Instruction *Builder::callTable(Type *returnType, FnTable *table, int slot, Value *receiver,
                                const std::vector<Value *> &arguments, const std::string &name) {
    if (slot < 0 || slot >= static_cast<int>(table->slots.size()))
        throw std::logic_error("Builder::callTable: table " + table->name + " has no slot " +
                               std::to_string(slot));
    std::vector<Value *> operands{receiver};
    operands.insert(operands.end(), arguments.begin(), arguments.end());
    Instruction *instruction = emit(Op::CallTable, returnType, nullptr, std::move(operands), name);
    instruction->table = table;
    instruction->field = slot;
    return instruction;
}

// ---------------------------------------------------------------- terminator'lar

Instruction *Builder::ret(Value *value) { return emit(Op::Ret, voidType(), nullptr, {value}); }

Instruction *Builder::retVoid() { return emit(Op::Ret, voidType(), nullptr, {}); }

Instruction *Builder::br(Block *target) {
    Instruction *instruction = emit(Op::Br, voidType(), nullptr, {});
    instruction->blocks = {target};
    return instruction;
}

Instruction *Builder::condBr(Value *condition, Block *whenTrue, Block *whenFalse) {
    Instruction *instruction = emit(Op::CondBr, voidType(), nullptr, {condition});
    instruction->blocks = {whenTrue, whenFalse};
    return instruction;
}

Instruction *Builder::safepoint() { return emit(Op::Safepoint, voidType(), nullptr, {}); }

Instruction *Builder::unreachable() { return emit(Op::Unreachable, voidType(), nullptr, {}); }

} // namespace saqut::hir
