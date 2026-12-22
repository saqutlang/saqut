#include "heavyir/PrinterInstruction.h"
#include "heavyir/PrinterText.h"

namespace saqut::hir::printing {

void InstructionPrinter::print(const Instruction &I, bool withResult) {
    if (!withResult) {
    } else if (I.dest)
        o_ += names_.name(I.dest) + " = ";
    else if (!I.type->isVoid())
        o_ += names_.name(&I) + " = ";
    body(I);
    if (withResult)
        o_ += locStr(I.loc);
}

void InstructionPrinter::body(const Instruction &I) {
    switch (I.op) {
    case Op::ConvWrap:
        wrappingConversion(I);
        break;
    case Op::Conv:
        conversion(I);
        break;
    case Op::Select:
        select(I);
        break;
    case Op::StructNew:
    case Op::ObjNew:
        construction(I);
        break;
    case Op::FieldGet:
        fieldGet(I);
        break;
    case Op::FieldSet:
        fieldSet(I);
        break;
    case Op::GlobalLoad:
        globalLoad(I);
        break;
    case Op::GlobalStore:
        globalStore(I);
        break;
    case Op::StringConst:
        stringLiteral(I);
        break;
    case Op::StringLen:
    case Op::StringLetters:
    case Op::BytesFind:
    case Op::StringSetLetters:
    case Op::StringNew:
    case Op::StringNewUninit:
    case Op::StringSetUnchecked:
    case Op::BytesCopy:
    case Op::StringConcat:
    case Op::StringEq:
    case Op::StringGet:
    case Op::StringGetUnchecked:
        named(I);
        break;
    case Op::OptNone:
        optNone(I);
        break;
    case Op::FnRef:
        functionReference(I);
        break;
    case Op::CallRuntime:
        runtimeCall(I);
        break;
    case Op::Call:
    case Op::CallIndirect:
        call(I);
        break;
    case Op::Bind:
        bind(I);
        break;
    case Op::AnyObjFrom:
        anyObjectFrom(I);
        break;
    case Op::CallTable:
        tableCall(I);
        break;
    case Op::CallBound:
        boundCall(I);
        break;
    case Op::Ret:
        ret(I);
        break;
    case Op::Br:
        branch(I);
        break;
    case Op::CondBr:
        conditionalBranch(I);
        break;
    case Op::Unreachable:
        keyword(I);
        break;
    case Op::Safepoint:
        keyword(I);
        break;
    default: // "<op> T a, b, ..." form: arithmetic, comparison, copy, array_*, opt_*,
             // retain/release
        typed(I);
        break;
    }
}

std::string InstructionPrinter::ops(const Instruction &I, size_t from) {
    std::string s;
    for (size_t k = from; k < I.ops.size(); ++k)
        s += (k > from ? ", " : "") + names_.name(I.ops[k]);
    return s;
}

// "(T a, T b)": the arguments of a call
void InstructionPrinter::arguments(const Instruction &I, size_t from) {
    o_ += "(";
    for (size_t k = from; k < I.ops.size(); ++k)
        o_ += (k > from ? ", " : "") + names_.typed(I.ops[k]);
    o_ += ")";
}

void InstructionPrinter::wrappingConversion(const Instruction &I) {
    o_ += "conv_wrap " + names_.typed(I.ops[0]) + " to " + I.type->str();
}

void InstructionPrinter::conversion(const Instruction &I) {
    o_ += "conv " + names_.typed(I.ops[0]) + " to " + I.type->str();
}

void InstructionPrinter::select(const Instruction &I) {
    o_ += "select " + I.aux->str() + " " + ops(I, 0);
}

void InstructionPrinter::construction(const Instruction &I) {
    o_ += std::string(opName(I.op)) + " " + I.aux->str() + " {";
    for (size_t k = 0; k < I.ops.size(); ++k)
        o_ += std::string(k ? ", " : " ") + I.aux->def->fields[I.fieldOrder[k]].name + ": " +
              names_.typed(I.ops[k]);
    o_ += " }";
}

void InstructionPrinter::fieldGet(const Instruction &I) {
    o_ += "field_get " + I.aux->str() + " " + names_.name(I.ops[0]) + ", " +
          I.aux->def->fields[I.field].name;
}

void InstructionPrinter::fieldSet(const Instruction &I) {
    o_ += "field_set " + I.aux->str() + " " + names_.name(I.ops[0]) + ", " +
          I.aux->def->fields[I.field].name + ", " + names_.typed(I.ops[1]);
}

void InstructionPrinter::globalLoad(const Instruction &I) {
    o_ += "global_load " + I.aux->str() + " @" + I.global->name;
}

void InstructionPrinter::globalStore(const Instruction &I) {
    o_ += "global_store " + I.aux->str() + " @" + I.global->name + ", " + names_.name(I.ops[0]);
}

void InstructionPrinter::stringLiteral(const Instruction &I) {
    o_ += "string_const " + escape(I.str);
}

void InstructionPrinter::named(const Instruction &I) {
    o_ += std::string(opName(I.op)) + " " + ops(I, 0);
}

void InstructionPrinter::optNone(const Instruction &I) { o_ += "opt_none " + I.aux->str(); }

void InstructionPrinter::functionReference(const Instruction &I) {
    o_ += "fn_ref " + I.type->str() + " @" + I.callee->name;
}

void InstructionPrinter::runtimeCall(const Instruction &I) {
    o_ += "call_runtime " + I.type->str() + " @" + I.str;
    arguments(I, 0);
}

void InstructionPrinter::call(const Instruction &I) {
    o_ += "call " + I.type->str() + " ";
    size_t from = 0;
    if (I.op == Op::Call)
        o_ += "@" + I.callee->name;
    else {
        o_ += names_.name(I.ops[0]);
        from = 1;
    }
    arguments(I, from);
}

void InstructionPrinter::bind(const Instruction &I) {
    o_ += "bind " + I.aux->str() + " " + ops(I, 0);
}

void InstructionPrinter::anyObjectFrom(const Instruction &I) {
    o_ += "anyobj_from " + I.table->name + " " + ops(I, 0);
}

void InstructionPrinter::tableCall(const Instruction &I) {
    o_ += "call_table " + I.type->str() + " " + I.table->name + "." + I.table->slots[I.field].name +
          " " + names_.name(I.ops[0]);
    arguments(I, 1);
}

void InstructionPrinter::boundCall(const Instruction &I) {
    o_ += "call_bound " + I.type->str() + " " + names_.name(I.ops[0]);
    arguments(I, 1);
}

void InstructionPrinter::ret(const Instruction &I) {
    o_ += I.ops.empty() ? "ret void" : "ret " + names_.typed(I.ops[0]);
}

void InstructionPrinter::branch(const Instruction &I) { o_ += "br " + names_.block(I.blocks[0]); }

void InstructionPrinter::conditionalBranch(const Instruction &I) {
    o_ += "br " + names_.name(I.ops[0]) + " ? " + names_.block(I.blocks[0]) + " : " +
          names_.block(I.blocks[1]);
}

void InstructionPrinter::keyword(const Instruction &I) { o_ += opName(I.op); }

void InstructionPrinter::typed(const Instruction &I) {
    // "<op> T a, b, ..." form: arithmetic, comparison, copy, array_*, opt_*,
    // retain/release
    o_ += std::string(opName(I.op)) + " " + I.aux->str() + " " + ops(I, 0);
}

} // namespace saqut::hir::printing
