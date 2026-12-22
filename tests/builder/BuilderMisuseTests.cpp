// Builder breaking tests (1/2): names, state machine, instruction preconditions, location and
// constant limits. Contract (Builder.h): a duplicate name -> nullptr; API misuse ->
// std::logic_error.
#include "builder/BuilderTests.h"

#include "heavyir/Parser.h"

namespace saqut::driver {

using namespace hir;

namespace {

struct Scratch {
    Module module{"scratch"};
    Builder builder{module};
};

void testReservedAndDuplicateNames(BuilderTestReport &report) {
    Scratch s;
    for (const char *reserved : {"i64", "u8", "i1", "opt", "array", "string", "null", "zeroinit",
                                 "true", "fn", "f32", "void", "bool"})
        report.check(s.builder.declareStruct(reserved) == nullptr,
                     std::string("name: reserved type name '") + reserved + "' is rejected");
    for (const char *allowed : {"i", "u", "I64", "i64x", "_i8", "Node"})
        report.check(s.builder.declareStruct(allowed) != nullptr,
                     std::string("name: '") + allowed + "' is not reserved");
    report.check(s.builder.declareObject("Node") == nullptr,
                 "name: a name that exists as a struct cannot be defined again as an obj");
    report.check(s.builder.declareStruct("Node") == nullptr,
                 "name: the same struct cannot be defined twice");
    Type *i64 = s.builder.intType(64, true);
    report.check(s.builder.declareFunction("f", i64, {}) != nullptr &&
                     s.builder.declareFunction("f", i64, {}) == nullptr,
                 "name: a repeated function is nullptr");
    report.check(s.builder.declareExternFunction("f", i64, {}) == nullptr,
                 "name: a function with the same name as an extern is nullptr");
    report.expectLogicError("name: a mismatched parameter name count is logic_error",
                            [&] { s.builder.declareFunction("g", i64, {i64, i64}, {"a"}); });
    TypeDef *twice = s.builder.declareStruct("Twice");
    report.check(s.builder.addField(twice, "a", i64) == 0 &&
                     s.builder.addField(twice, "b", i64) == 1,
                 "name: field indices are given in order");
    report.check(s.builder.addField(twice, "a", s.builder.boolType()) == -1,
                 "name: a duplicate field name returns -1");
    report.check(twice->fields.size() == 2 && twice->fields[0].type == i64,
                 "name: a rejected field is not added and the first field does not change");
    report.check(s.builder.addField(twice, "A", i64) == 2, "name: field names are case sensitive");
    Function *unnamed = s.builder.declareFunction("h", i64, {i64, i64});
    report.check(unnamed && unnamed->params[0]->name.empty(),
                 "name: parameter names may be left empty");
    report.expectLogicError("owned: a parameter index past the end is logic_error",
                            [&] { s.builder.setParameterOwned(unnamed, 2); });
    s.builder.setParameterOwned(unnamed, 1);
    report.check(!unnamed->params[0]->owned && unnamed->params[1]->owned,
                 "owned: only the marked parameter is owned");
}

void testVariableAndBlockNames(BuilderTestReport &report) {
    Scratch s;
    Type *i64 = s.builder.intType(64, true);
    Function *f = s.builder.declareFunction("f", i64, {});
    s.builder.beginFunction(f);
    report.check(s.builder.declareVariable(i64, "x", s.builder.constSigned(i64, 0)) != nullptr,
                 "name: the first variable is defined");
    report.check(s.builder.declareVariable(i64, "x", s.builder.constSigned(i64, 1)) == nullptr,
                 "name: a repeated variable is nullptr");
    report.check(s.builder.declareUninitializedVariable(i64, "x") == nullptr,
                 "name: a repeated uninit variable is nullptr");
    report.check(f->vars.size() == 1, "name: a rejected variable was not added to the function",
                 std::to_string(f->vars.size()));
    report.check(s.builder.declareBlock("entry") == s.builder.entryBlock(),
                 "name: the name 'entry' finds the entry block");
    report.check(s.builder.appendBlock("entry") == nullptr,
                 "name: the entry block cannot be placed a second time");
    report.check(s.builder.appendBlock("b") != nullptr && s.builder.appendBlock("b") == nullptr,
                 "name: a repeated block is nullptr");
    report.check(s.builder.findVariable("x") != nullptr && s.builder.findVariable("y") == nullptr,
                 "name: findVariable");
    s.builder.endFunction();
}

void testStateMachine(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    report.expectLogicError("state: an instruction with no open function",
                            [&] { b.add(i64, nullptr, nullptr); });
    report.expectLogicError("state: a block with no open function", [&] { b.declareBlock("x"); });
    report.expectLogicError("state: a variable with no open function",
                            [&] { b.declareVariable(i64, "x", nullptr); });
    report.expectLogicError("state: endFunction with no open function", [&] { b.endFunction(); });
    Function *f = b.declareFunction("f", i64, {});
    Function *g = b.declareFunction("g", i64, {});
    Function *external = b.declareExternFunction("e", i64, {});
    report.expectLogicError("state: an extern function cannot get a body",
                            [&] { b.beginFunction(external); });
    b.beginFunction(f);
    report.expectLogicError("state: a second beginFunction", [&] { b.beginFunction(g); });
    b.ret(b.constSigned(i64, 0));
    b.endFunction();
    report.expectLogicError("state: a function whose body is built cannot be reopened",
                            [&] { b.beginFunction(f); });
    b.beginFunction(g);
    Block *foreign = f->blocks[0].get();
    report.expectLogicError("state: a block of another function cannot be the insertion point",
                            [&] { b.setInsertionBlock(foreign); });
    b.ret(b.constSigned(i64, 0));
    b.endFunction();
    report.check(verify(s.module).empty(), "state: rejected calls did not corrupt the module",
                 verify(s.module).empty() ? "" : verify(s.module)[0]);
}

void testCommandPreconditions(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    TypeDef *pair = b.declareStruct("Pair");
    b.addField(pair, "a", i64);
    Function *f = b.declareFunction("f", i64, {i64}, {"x"});
    b.beginFunction(f);
    Value *x = f->params[0].get();
    report.expectLogicError("instruction: binary(Neg) logic_error",
                            [&] { b.binary(Op::Neg, i64, x, x); });
    report.expectLogicError("instruction: binary(Not) logic_error",
                            [&] { b.binary(Op::Not, i64, x, x); });
    report.expectLogicError("instruction: unary(Add) logic_error",
                            [&] { b.unary(Op::Add, i64, x); });
    report.expectLogicError("instruction: compare(Add) logic_error",
                            [&] { b.compare(Op::Add, i64, x, x); });
    report.expectLogicError("instruction: fieldGet with a negative field index",
                            [&] { b.fieldGet(pair->type, x, -1); });
    report.expectLogicError("instruction: fieldGet with an overflowing field index",
                            [&] { b.fieldGet(pair->type, x, 1); });
    report.expectLogicError("instruction: fieldGet on a type with no fields (i64)",
                            [&] { b.fieldGet(i64, x, 0); });
    report.expectLogicError("instruction: fieldGet with a null type",
                            [&] { b.fieldGet(nullptr, x, 0); });
    report.expectLogicError("instruction: bind with a function type that has no parameters",
                            [&] { b.bind(b.functionType(i64, {}), x, x); });
    report.expectLogicError("instruction: bind with a non-function type",
                            [&] { b.bind(i64, x, x); });
    FnTable *table = b.declareFunctionTable("T");
    b.addSlot(table, "f", b.functionType(i64, {}));
    report.check(b.declareFunctionTable("T") == nullptr,
                 "name: a function table defined twice is nullptr");
    report.check(b.addSlot(table, "f", b.functionType(i64, {})) == -1,
                 "name: a slot defined twice is -1");
    report.expectLogicError("instruction: callTable with a slot out of range",
                            [&] { b.callTable(i64, table, 1, x, {}); });
    report.expectLogicError("instruction: callTable with a negative slot",
                            [&] { b.callTable(i64, table, -1, x, {}); });
    report.expectLogicError("instruction: a debug field index that overflows",
                            [&] { b.setFieldDebugName(pair, 1, "x"); });
    Instruction *blockInstruction = b.add(i64, x, x);
    report.expectLogicError("instruction: a block instruction cannot be a $variable initializer",
                            [&] { b.declareVariableFrom(i64, "v", blockInstruction); });
    report.check(f->blocks[0]->insts.size() == 1,
                 "instruction: rejected calls added no instruction",
                 std::to_string(f->blocks[0]->insts.size()));
    report.expectLogicError("instruction: globalLoad of a missing global",
                            [&] { b.globalLoad(nullptr); });
    report.expectLogicError("instruction: globalStore to a missing global",
                            [&] { b.globalStore(nullptr, x); });
    GlobalVariable *global = b.declareGlobal("g", i64);
    report.check(global != nullptr && b.declareGlobal("g", i64) == nullptr,
                 "name: a global defined twice is nullptr");
    for (Op op : {Op::Add, Op::Sub, Op::Mul, Op::Div, Op::Rem, Op::AddWrap, Op::SubWrap,
                  Op::MulWrap, Op::And, Op::Or, Op::Xor, Op::Shl, Op::Shr})
        report.check(b.binary(op, i64, x, x)->op == op,
                     std::string("instruction: binary(") + opName(op) + ") is accepted");
    for (Op op : {Op::Eq, Op::Ne, Op::Lt, Op::Le, Op::Gt, Op::Ge})
        report.check(b.compare(op, i64, x, x)->type->isBool(),
                     std::string("instruction: compare(") + opName(op) + ") returns bool");
    b.ret(x);
    b.endFunction();
}

// struct_new/obj_new: fieldOrder and the operands keep the given field order (the order in the
// text)
void testNewFieldOrder(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    TypeDef *pair = b.declareStruct("Pair");
    b.addField(pair, "a", i64);
    b.addField(pair, "b", i64);
    b.beginFunction(b.declareFunction("f", b.voidType(), {}));
    Value *one = b.constSigned(i64, 1), *two = b.constSigned(i64, 2);
    Instruction *created = b.structNew(pair->type, {{1, two}, {0, one}});
    report.check(
        created->fieldOrder == std::vector<int>({1, 0}) &&
            created->ops == std::vector<Value *>({two, one}),
        "instruction: the struct_new field order and operands are stored in the given order");
    Var *target = b.declareVariable(i64, "t", one);
    Instruction *assigned = b.assignTo(b.add(i64, one, two, "temp"), target);
    report.check(assigned->dest == target && assigned->name.empty(),
                 "instruction: assignTo redirects the result to the $variable and erases the "
                 "%temporary name");
    Instruction *empty = b.structNew(pair->type, {});
    report.check(empty->fieldOrder.empty() && empty->ops.empty(),
                 "instruction: a struct_new with no fields (an empty list) is accepted");
    b.retVoid();
    b.endFunction();
}

void testLocations(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    unsigned file = b.addFile("a.sqt");
    report.check(file == 1 && b.addFile("a.sqt") == 1 && b.addFile("b.sqt") == 2,
                 "location: file numbers are 1-based, the same path gets the same number");
    Type *i64 = b.intType(64, true);
    Function *f = b.declareFunction("f", i64, {i64}, {"x"});
    b.beginFunction(f);
    Value *x = f->params[0].get();
    b.setCurrentLocation({file, 5, 3});
    Var *v = b.declareVariable(i64, "v", b.constSigned(i64, 0));
    Instruction *located = b.add(i64, x, x);
    b.clearCurrentLocation();
    Instruction *unlocated = b.add(i64, x, x);
    b.setCurrentLocation({file, 6, 1});
    b.setInsertionInitializers();
    Instruction *initializer = b.stringConst("s");
    b.setInsertionBlock(b.entryBlock());
    b.setLocation(unlocated, {file, 9, 9});
    report.check(located->loc.line == 5 && located->loc.col == 3 && located->loc.file == file,
                 "location: the current location is attached to the instruction");
    report.check(v->loc.line == 5, "location: the current location is attached to the $variable");
    report.check(unlocated->loc.line == 9 && unlocated->loc.valid(),
                 "location: setLocation overwrites it afterwards");
    report.check(initializer->loc.line == 6,
                 "location: it is attached to the initial instruction too");
    Instruction *after = b.add(i64, x, x);
    report.check(after->loc.line == 6,
                 "location: it persists until cleared (attached to the next instruction too)");
    b.clearCurrentLocation();
    report.check(!b.add(i64, x, x)->loc.valid(),
                 "location: no location after clearCurrentLocation");
    b.ret(x);
    b.endFunction();
}

void testConstantExtremes(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Function *f = b.declareFunction("main", b.intType(64, true), {});
    b.beginFunction(f);
    b.declareVariable(b.intType(64, true), "min64", b.constSigned(b.intType(64, true), INT64_MIN));
    b.declareVariable(b.intType(64, false), "max64",
                      b.constInt(b.intType(64, false), ~(u128)0 >> 64));
    b.declareVariable(b.intType(8, true), "min8", b.constSigned(b.intType(8, true), -128));
    b.declareVariable(b.intType(8, false), "max8", b.constInt(b.intType(8, false), 255));
    b.declareVariable(b.floatType(64), "pi", b.constFloat(b.floatType(64), 0.1));
    b.declareVariable(b.boolType(), "yes", b.constBool(true));
    b.declareVariable(b.stringType(), "empty", b.constString(""));
    b.declareVariable(b.stringType(), "escapes", b.constString(std::string("a\"b\\c\n\0d çğ", 13)));
    b.ret(b.constSigned(b.intType(64, true), 0));
    b.endFunction();
    auto *minusOne = static_cast<ConstInt *>(b.constSigned(b.intType(8, true), -1));
    report.check(minusOne->value == 0xFF,
                 "constant: constSigned(i8, -1) is a bit pattern of the type width (0xFF)");
    auto *wide = static_cast<ConstInt *>(b.constSigned(b.intType(64, true), INT64_MIN));
    report.check(wide->value == (u128)1 << 63,
                 "constant: constSigned does not truncate a 64-bit value");
    std::string text = print(s.module);
    for (const char *expected : {"-9223372036854775808", "18446744073709551615", "-128", " 255",
                                 "0.10000000000000001", "true"})
        report.check(text.find(expected) != std::string::npos,
                     std::string("constant: limit value '") + expected + "' is printed", text);
    auto errors = verify(s.module);
    report.check(errors.empty(), "constant: the module with limit values verifies",
                 errors.empty() ? "" : errors[0]);
    std::string error;
    ParseOptions options;
    options.moduleName = "scratch";
    auto reparsed = parse(text, options, error);
    report.check(reparsed && print(*reparsed) == text,
                 "constant: limit values and an escaped string pass the round trip", error);
}

} // namespace

void runBuilderMisuseTests(BuilderTestReport &report) {
    report.guard("names", [&] { testReservedAndDuplicateNames(report); });
    report.guard("variable and block names", [&] { testVariableAndBlockNames(report); });
    report.guard("state machine", [&] { testStateMachine(report); });
    report.guard("instruction preconditions", [&] { testCommandPreconditions(report); });
    report.guard("field order", [&] { testNewFieldOrder(report); });
    report.guard("location", [&] { testLocations(report); });
    report.guard("constant limits", [&] { testConstantExtremes(report); });
}

} // namespace saqut::driver
