// Five programs built by hand with the Builder: counterparts of tests/hir/{fib,structs,strings,list,uninit_branch}.hir.
// Coverage: arithmetic, branching, loops, calls (direct/indirect), struct, string,
// obj/opt, uninit/init, explicit retain/release, SrcLoc and debug tags. Text and output equality
// is checked in BuilderTests.cpp.
#include "builder/BuilderTests.h"

namespace saqut::driver {

using namespace hir;

namespace {

void locate(Builder &builder, Instruction *instruction, unsigned file, unsigned line,
            unsigned column) {
    builder.setLocation(instruction, SrcLoc{file, line, column});
}

// Place a block and make it the insertion point (in the tests/hir files blocks come in definition order)
void openBlock(Builder &builder, Block *block) {
    builder.placeBlock(block);
    builder.setInsertionBlock(block);
}

} // namespace

// ---------------------------------------------------------------- fib.hir

static void buildFibRecursive(Builder &b, Function *fib, unsigned file) {
    Type *i64 = b.intType(64, true);
    Value *n = fib->params[0].get();
    b.beginFunction(fib);
    Block *base = b.declareBlock("base");
    Block *rec = b.declareBlock("rec");
    b.condBr(b.compare(Op::Le, i64, n, b.constSigned(i64, 1), "small"), base, rec);
    openBlock(b, base);
    b.ret(n);
    openBlock(b, rec);
    auto *n1 = b.sub(i64, n, b.constSigned(i64, 1), "n1");
    locate(b, n1, file, 3, 14);
    auto *a = b.call(fib, {n1}, "a");
    auto *n2 = b.sub(i64, n, b.constSigned(i64, 2), "n2");
    locate(b, n2, file, 3, 28);
    auto *second = b.call(fib, {n2}, "b");
    auto *r = b.add(i64, a, second, "r");
    locate(b, r, file, 3, 12);
    b.ret(r);
    b.endFunction();
}

static void buildFibIterative(Builder &b, Function *fibIter, unsigned file) {
    Type *i64 = b.intType(64, true);
    Value *n = fibIter->params[0].get();
    b.beginFunction(fibIter);
    Var *i = b.declareVariable(i64, "i", b.constSigned(i64, 0));
    Var *first = b.declareVariable(i64, "first", b.constSigned(i64, 0));
    Var *second = b.declareVariable(i64, "second", b.constSigned(i64, 1));
    Block *loop = b.declareBlock("loop");
    b.br(loop);
    openBlock(b, loop);
    Block *body = b.declareBlock("body");
    Block *exit = b.declareBlock("exit");
    b.condBr(b.compare(Op::Ge, i64, i, n, "done"), exit, body);
    openBlock(b, body);
    auto *next = b.add(i64, first, second, "next");
    locate(b, next, file, 9, 20);
    b.assignTo(b.copy(i64, second), first);
    b.assignTo(b.copy(i64, next), second);
    b.assignTo(b.add(i64, i, b.constSigned(i64, 1)), i);
    b.br(loop);
    openBlock(b, exit);
    b.ret(first);
    b.endFunction();
}

std::unique_ptr<Module> buildFibProgram() {
    auto module = std::make_unique<Module>("fib.hir");
    Builder b(*module);
    unsigned file = b.addFile("tests/hir/fib.sqt");
    Type *i64 = b.intType(64, true);
    Type *fnType = b.functionType(i64, {i64});
    Function *printInt = b.declareExternFunction("print_i64", b.voidType(), {i64});
    Function *fib = b.declareFunction("fib", i64, {i64}, {"n"});
    b.setLocation(fib, {file, 1, 1});
    Function *fibIter = b.declareFunction("fibIter", i64, {i64}, {"n"});
    b.setLocation(fibIter, {file, 6, 1});
    Function *apply = b.declareFunction("apply", i64, {fnType, i64}, {"f", "x"});
    Function *mainFunction = b.declareFunction("main", i64, {});
    buildFibRecursive(b, fib, file);
    buildFibIterative(b, fibIter, file);

    b.beginFunction(apply);
    b.ret(b.callIndirect(i64, apply->params[0].get(), {apply->params[1].get()}, "r"));
    b.endFunction();

    b.beginFunction(mainFunction);
    auto *r = b.call(fib, {b.constSigned(i64, 40)}, "r");
    b.call(printInt, {r});
    auto *iterative = b.call(fibIter, {b.constSigned(i64, 90)}, "it");
    b.call(printInt, {iterative});
    auto *pointer = b.functionReference(fib, "fp");
    b.call(printInt, {b.call(apply, {pointer, b.constSigned(i64, 30)}, "x")});
    b.ret(b.constSigned(i64, 0));
    b.endFunction();
    return module;
}

// ---------------------------------------------------------------- structs.hir

std::unique_ptr<Module> buildStructsProgram() {
    auto module = std::make_unique<Module>("structs.hir");
    Builder b(*module);
    b.addFile("tests/hir/structs.sqt");
    Type *i64 = b.intType(64, true);
    Type *text = b.stringType();
    TypeDef *pairDef = b.declareStruct("Pair");
    b.addField(pairDef, "name", text);
    b.addField(pairDef, "score", i64);
    TypeDef *pointDef = b.declareStruct("Point");
    b.addField(pointDef, "x", i64);
    b.addField(pointDef, "y", i64);
    Type *pair = pairDef->type, *point = pointDef->type;
    Function *printString = b.declareExternFunction("print_str", b.voidType(), {text});
    Function *printInt = b.declareExternFunction("print_i64", b.voidType(), {i64});
    Function *mainFunction = b.declareFunction("main", i64, {});

    b.beginFunction(mainFunction);
    Var *pt = b.declareVariable(point, "pt", b.constZero(point));
    auto *ali = b.stringConst("ali", "ali");
    auto *one = b.stringConst("-1", "one");
    auto *name = b.stringConcat(ali, one, "name");
    auto *p = b.structNew(pair, {{1, b.constSigned(i64, 7)}, {0, name}}, "p");
    b.call(printString, {b.fieldGet(pair, p, 0, "nm")});
    b.call(printInt, {b.fieldGet(pair, p, 1, "sc")});
    b.retain(pair, p);
    auto *array = b.arrayNew(pair, b.constSigned(i64, 1), "arr");
    b.arrayPush(pair, array, p);
    b.arrayPush(pair, array, p);
    auto *q = b.structNew(pair, {{0, ali}, {1, b.constSigned(i64, 1)}}, "q");
    b.arrayPush(pair, array, q);
    b.call(printInt, {b.arrayLen(pair, array, "len")});
    auto *first = b.arrayGet(pair, array, b.constSigned(i64, 1), "first");
    b.call(printString, {b.fieldGet(pair, first, 0, "fn")});
    b.fieldSet(point, pt, 0, b.constSigned(i64, 4));
    b.fieldSet(point, pt, 1, b.constSigned(i64, 6));
    auto *px = b.fieldGet(point, pt, 0,
                          "px"); // C++ argument order is unspecified: separate statements for instruction order
    auto *py = b.fieldGet(point, pt, 1, "py");
    auto *sum = b.add(i64, px, py, "sum");
    b.call(printInt, {sum});
    b.release(b.arrayType(pair), array);
    b.ret(b.constSigned(i64, 0));
    b.endFunction();

    b.setTypeDebugName(pairDef, "Pair");
    b.setTypeDebugKind(pairDef, "record");
    b.setTypeDebugName(pointDef, "Point");
    b.setTypeDebugKind(pointDef, "abcd");
    b.setVariableDebugName(pt, "point");
    return module;
}

// ---------------------------------------------------------------- strings.hir

std::unique_ptr<Module> buildStringsProgram() {
    auto module = std::make_unique<Module>("strings.hir");
    Builder b(*module);
    unsigned file = b.addFile("tests/hir/strings.sqt");
    Type *i64 = b.intType(64, true);
    Type *text = b.stringType();
    Function *printString = b.declareExternFunction("print_str", b.voidType(), {text});
    Function *printInt = b.declareExternFunction("print_i64", b.voidType(), {i64});
    Function *printBool = b.declareExternFunction("print_bool", b.voidType(), {b.boolType()});
    Function *mainFunction = b.declareFunction("main", i64, {});
    Function *greeting = b.declareFunction("greeting", text, {});

    b.beginFunction(mainFunction);
    auto *hello = b.stringConst("Merhaba", "hello");
    auto *separator = b.stringConst(", ", "sep");
    auto *world = b.stringConst("dünya", "world");
    auto *a = b.stringConcat(hello, separator, "a");
    locate(b, a, file, 2, 11);
    auto *joined = b.stringConcat(a, world, "b");
    locate(b, joined, file, 2, 19);
    b.call(printString, {joined});
    b.call(printInt, {b.stringLen(joined, "len")});
    auto *same = b.stringConst("Merhaba, dünya", "same");
    b.call(printBool, {b.stringEq(joined, same, "eq")});
    b.call(printBool, {b.stringEq(joined, hello, "ne")});
    b.retain(text, hello);
    for (int i = 0; i < 3; ++i)
        b.release(text, hello);
    b.call(printString, {hello});
    auto *literal = b.call(greeting, {}, "lit");
    b.call(printString, {literal});
    b.release(text, literal);
    b.release(text, a);
    b.release(text, joined);
    b.ret(b.constSigned(i64, 0));
    b.endFunction();

    b.beginFunction(greeting);
    b.ret(b.stringConst("Merhaba", "s"));
    b.endFunction();
    return module;
}

// ---------------------------------------------------------------- list.hir

// Walk loop: sum and count share the same skeleton; only the body differs
static void buildListWalk(Builder &b, Function *function, TypeDef *nodeDef, bool sumValues) {
    Type *i64 = b.intType(64, true);
    Type *node = nodeDef->type;
    Type *optNode = b.optType(node);
    b.beginFunction(function);
    Var *cur = b.declareVariable(optNode, "cur", b.constNull(optNode));
    Var *accumulator = b.declareVariable(i64, sumValues ? "s" : "c", b.constSigned(i64, 0));
    b.assignTo(b.optSome(node, function->params[0].get()), cur);
    Block *loop = b.declareBlock("loop");
    b.br(loop);
    openBlock(b, loop);
    Block *body = b.declareBlock("body");
    Block *done = b.declareBlock("done");
    b.condBr(b.optIs(node, cur, "has"), body, done);
    openBlock(b, body);
    auto *current = b.optUnwrap(node, cur, "n");
    Value *step = sumValues ? (Value *)b.fieldGet(node, current, 0, "v") : b.constSigned(i64, 1);
    b.assignTo(b.add(i64, accumulator, step), accumulator);
    b.assignTo(b.fieldGet(node, current, 1), cur);
    b.br(loop);
    openBlock(b, done);
    b.ret(accumulator);
    b.endFunction();
}

static void buildListBuild(Builder &b, Function *build, TypeDef *nodeDef) {
    Type *i64 = b.intType(64, true);
    Type *node = nodeDef->type;
    Type *optNode = b.optType(node);
    b.beginFunction(build);
    Var *head = b.declareVariable(optNode, "head", b.constNull(optNode));
    Var *i = b.declareVariable(i64, "i", b.constSigned(i64, 0));
    Block *loop = b.declareBlock("loop");
    b.br(loop);
    openBlock(b, loop);
    Block *body = b.declareBlock("body");
    Block *done = b.declareBlock("done");
    b.condBr(b.compare(Op::Lt, i64, i, build->params[0].get(), "more"), body, done);
    openBlock(b, body);
    auto *value = b.add(i64, i, b.constSigned(i64, 1), "v");
    auto *created = b.objNew(node, {{0, value}, {1, head}}, "node");
    b.assignTo(b.optSome(node, created), head);
    b.assignTo(b.copy(i64, value), i);
    b.br(loop);
    openBlock(b, done);
    b.ret(b.optUnwrap(node, head, "h"));
    b.endFunction();
    b.setFunctionDebugName(build, "List.build");
    b.setFunctionDebugKind(build, "static");
    b.markVariableArtificial(i);
}

std::unique_ptr<Module> buildListProgram() {
    auto module = std::make_unique<Module>("list.hir");
    Builder b(*module);
    b.addFile("tests/hir/list.sqt");
    Type *i64 = b.intType(64, true);
    TypeDef *nodeDef = b.declareObject("Node");
    b.addField(nodeDef, "val", i64);
    b.addField(nodeDef, "next", b.optType(nodeDef->type));
    Type *node = nodeDef->type;
    Function *printInt = b.declareExternFunction("print_i64", b.voidType(), {i64});
    Function *build = b.declareFunction("build", node, {i64}, {"n"});
    Function *sum = b.declareFunction("sum", i64, {node}, {"head"});
    Function *count = b.declareFunction("count", i64, {node}, {"head"});
    Function *mainFunction = b.declareFunction("main", i64, {});
    buildListBuild(b, build, nodeDef);
    buildListWalk(b, sum, nodeDef, true);
    buildListWalk(b, count, nodeDef, false);

    b.beginFunction(mainFunction);
    b.setInsertionInitializers(); // `var Node $h = call Node @build(...)`: an owned (+1) call
                                  // is the initial value
    auto *built = b.call(build, {b.constSigned(i64, 1000)});
    Var *h = b.declareVariableFrom(node, "h", built);
    b.setInsertionBlock(b.entryBlock());
    b.call(printInt, {b.call(count, {h}, "c")});
    b.call(printInt, {b.call(sum, {h}, "s")});
    b.call(printInt, {b.fieldGet(node, h, 0, "v")});
    b.release(node, h);
    b.ret(b.constSigned(i64, 0));
    b.endFunction();

    b.setTypeDebugName(nodeDef, "Node");
    b.setTypeDebugKind(nodeDef, "class");
    b.setFieldDebugName(nodeDef, 0, "value");
    return module;
}

// ---------------------------------------------------------------- uninit_branch.hir

static void buildUninitLabel(Builder &b, Function *label) {
    Type *i64 = b.intType(64, true);
    Type *text = b.stringType();
    b.beginFunction(label);
    Var *result = b.declareUninitializedVariable(text, "s");
    Var *small = b.declareVariable(text, "a", b.constString("small"));
    Var *large = b.declareVariable(text, "b", b.constString("large"));
    Var *empty = b.declareVariable(text, "e", b.constString(""));
    auto *isLarge = b.compare(Op::Gt, i64, label->params[0].get(), b.constSigned(i64, 10), "c");
    Block *yes = b.declareBlock("yes");
    Block *no = b.declareBlock("no");
    Block *join = b.declareBlock("son");
    b.condBr(isLarge, yes, no);
    openBlock(b, yes);
    b.init(text, result, b.stringConcat(large, empty, "t"));
    b.br(join);
    openBlock(b, no);
    b.init(text, result, b.stringConcat(small, empty, "t2"));
    b.br(join);
    openBlock(b, join);
    b.ret(result);
    b.endFunction();
}

static void buildUninitMain(Builder &b, Function *mainFunction, Function *label,
                            Function *printString, Function *printInt) {
    Type *i64 = b.intType(64, true);
    Type *text = b.stringType();
    b.beginFunction(mainFunction);
    Var *accumulator = b.declareUninitializedVariable(text, "acc");
    Var *unit = b.declareVariable(text, "u", b.constString("ab"));
    Var *empty = b.declareVariable(text, "e", b.constString(""));
    Var *i = b.declareVariable(i64, "i", b.constSigned(i64, 0));
    b.init(text, accumulator, b.stringConcat(unit, empty, "first"));
    Block *loop = b.declareBlock("loop");
    b.br(loop);
    openBlock(b, loop);
    Block *body = b.declareBlock("body");
    Block *done = b.declareBlock("done");
    b.condBr(b.compare(Op::Lt, i64, i, b.constSigned(i64, 2), "c"), body, done);
    openBlock(b, body);
    auto *next = b.stringConcat(accumulator, unit, "n");
    b.release(text, accumulator);
    b.assignTo(b.copy(text, next), accumulator);
    b.assignTo(b.add(i64, i, b.constSigned(i64, 1)), i);
    b.br(loop);
    openBlock(b, done);
    auto *x = b.call(label, {b.constSigned(i64, 3)}, "x");
    b.call(printString, {x});
    b.release(text, x);
    auto *y = b.call(label, {b.constSigned(i64, 30)}, "y");
    b.call(printString, {y});
    b.release(text, y);
    b.call(printString, {accumulator});
    b.release(text, accumulator);
    b.call(printInt, {i});
    b.ret(b.constSigned(i64, 0));
    b.endFunction();
}

std::unique_ptr<Module> buildUninitBranchProgram() {
    auto module = std::make_unique<Module>("uninit_branch.hir");
    Builder b(*module);
    Type *i64 = b.intType(64, true);
    Type *text = b.stringType();
    Function *printString = b.declareExternFunction("print_str", b.voidType(), {text});
    Function *printInt = b.declareExternFunction("print_i64", b.voidType(), {i64});
    Function *label = b.declareFunction("label", text, {i64}, {"n"});
    Function *mainFunction = b.declareFunction("main", i64, {});
    buildUninitLabel(b, label);
    buildUninitMain(b, mainFunction, label, printString, printInt);
    return module;
}

} // namespace saqut::driver
