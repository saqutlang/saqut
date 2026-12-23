// Builder breaking tests (2/2): block order and forward references, operand back-patching, initial
// instructions, destructor, a large chain, unnamed temporaries and the "the Builder does not reject wrong IR, verify()
// catches it" parity (the same message as the .hir text).
#include "builder/BuilderTests.h"

#include "heavyir/Parser.h"

#include <algorithm>

namespace saqut::driver {

using namespace hir;

namespace {

struct Scratch {
    Module module{"scratch"};
    Builder builder{module};
};

// "7:5: message" / "@main/entry: message" -> "message" (the text location and the block name are written differently, the rule
// is the same)
std::string withoutPosition(const std::string &error) {
    auto at = error.find(": ");
    return at == std::string::npos ? error : error.substr(at + 2);
}

void testBlockOrderAndForwardReferences(BuilderTestReport &report,
                                        const backend::JitOptions &options) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    Function *f = b.declareFunction("main", i64, {});
    b.beginFunction(f);
    Block *first = b.declareBlock("A");
    b.br(first);
    Block *whenTrue = b.declareBlock("C");
    Block *whenFalse = b.declareBlock("B");
    b.placeBlock(whenTrue); // reference order A, C, B; placement order C, A, B
    b.setInsertionBlock(whenTrue);
    b.ret(b.constSigned(i64, 42));
    b.placeBlock(first);
    b.setInsertionBlock(first);
    b.condBr(b.constBool(true), whenTrue, whenFalse);
    b.placeBlock(whenFalse);
    b.setInsertionBlock(whenFalse);
    b.ret(b.constSigned(i64, 7));
    b.endFunction();
    std::string order;
    for (auto &block : f->blocks)
        order += block->name + " ";
    report.check(order == "entry C A B ", "block: the order follows placement, not reference", order);
    auto errors = verify(s.module);
    report.check(errors.empty(), "block: a function with out-of-order placement verifies",
                 errors.empty() ? "" : errors[0]);
    auto run = runBuiltModule(s.module, options);
    report.check(run.code == 42, "block: the branch goes to the right block (exit 42)",
                 std::to_string(run.code) + " " + run.errors);
}

void testUnplacedBlocks(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Function *f = b.declareFunction("main", b.voidType(), {});
    b.beginFunction(f);
    Block *ghost = b.declareBlock("ghost");
    b.br(ghost);
    report.check(b.unplacedBlocks().size() == 1 && b.unplacedBlocks()[0] == ghost &&
                     !b.isPlaced(ghost),
                 "block: a block referenced but not placed is in unplacedBlocks");
    report.check(b.placeBlock(ghost) && !b.placeBlock(ghost) && b.isPlaced(ghost),
                 "block: a second placement is false");
    Block *forgotten = b.declareBlock("forgotten");
    b.endFunction();
    bool appended =
        !f->blocks.empty() && f->blocks.back().get() == forgotten && forgotten->insts.empty();
    report.check(appended, "block: endFunction appends an unplaced block at the end (it is not left ownerless)");
    auto errors = verify(s.module);
    report.check(!errors.empty(), "block: verify() catches blocks without a terminator");
}

void testOperandBackPatching(BuilderTestReport &report, const backend::JitOptions &options) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    Function *f = b.declareFunction("main", i64, {});
    b.beginFunction(f);
    Instruction *sum =
        b.add(i64, nullptr, nullptr, "s"); // forward reference: the operands are filled in later
    b.replaceOperand(sum, 0, b.constSigned(i64, 40));
    b.replaceOperand(sum, 1, b.constSigned(i64, 2));
    b.ret(sum);
    b.endFunction();
    report.expectLogicError("operand: an out-of-range index",
                            [&] { b.replaceOperand(sum, 2, nullptr); });
    auto errors = verify(s.module);
    report.check(errors.empty(), "operand: an instruction filled with replaceOperand verifies",
                 errors.empty() ? "" : errors[0]);
    auto run = runBuiltModule(s.module, options);
    report.check(run.code == 42, "operand: the filled-in operands run (40+2 = 42)",
                 std::to_string(run.code));
}

void testUseBeforeDefinition(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    Value *one = b.constSigned(i64, 1);
    Function *f = b.declareFunction("main", i64, {});
    b.beginFunction(f);
    Instruction *use = b.add(i64, nullptr, one, "use");
    Instruction *definition = b.add(i64, one, one, "def");
    b.replaceOperand(use, 0, definition); // the use comes BEFORE the definition
    b.ret(use);
    b.endFunction();
    report.check(!verify(s.module).empty(), "operand: verify() catches a use before the definition");
}

void testInitializerInstructions(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    TypeDef *box = b.declareObject("Box");
    b.addField(box, "v", i64);
    Function *f = b.declareFunction("main", i64, {});
    b.beginFunction(f);
    b.setInsertionInitializers();
    Instruction *created = b.objNew(box->type, {{0, b.constSigned(i64, 5)}});
    Var *boxed = b.declareVariableFrom(box->type, "b", created);
    report.check(f->initInsts.size() == 1 && f->blocks[0]->insts.empty() &&
                     created->parent == nullptr,
                 "initializer: the instruction is in initInsts, not in the block");
    report.check(boxed && boxed->initInst == created && boxed->init == nullptr,
                 "initializer: the variable is bound to the instruction");
    b.setInsertionBlock(b.entryBlock());
    b.release(box->type, boxed);
    b.ret(b.constSigned(i64, 0));
    report.check(f->initInsts.size() == 1 && f->blocks[0]->insts.size() == 2,
                 "initializer: setInsertionBlock returns to inserting into the block");
    b.endFunction();
}

void testDestructorKeepsModuleValid(BuilderTestReport &report) {
    Module module("scratch");
    Function *f = nullptr;
    {
        Builder b(module);
        f = b.declareFunction("main", b.voidType(), {});
        b.beginFunction(f);
        b.br(b.declareBlock("pending")); // the Builder is destroyed without endFunction being called
    }
    report.check(f->blocks.size() == 2 && f->blocks[1]->name == "pending",
                 "destructor: the pending block of the open function is handed over to the module");
    report.check(!print(module).empty() && !verify(module).empty(),
                 "destructor: the module can be printed and the verifier sees no ownerless block");
}

void testLongBlockChain(BuilderTestReport &report, const backend::JitOptions &options) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    Function *f = b.declareFunction("main", i64, {});
    b.beginFunction(f);
    constexpr int kChainLength = 2000;
    Block *next = b.declareBlock("b0");
    b.br(next);
    for (int i = 0; i < kChainLength; ++i) {
        b.placeBlock(next);
        b.setInsertionBlock(next);
        if (i + 1 == kChainLength) {
            b.ret(b.constSigned(i64, 42));
            break;
        }
        next = b.declareBlock("b" + std::to_string(i + 1));
        b.br(next);
    }
    b.endFunction();
    auto errors = verify(s.module);
    report.check(errors.empty() && f->blocks.size() == kChainLength + 1,
                 "large: a chain of 2000 blocks verifies", errors.empty() ? "" : errors[0]);
    auto run = runBuiltModule(s.module, options);
    report.check(run.code == 42, "large: a chain of 2000 blocks runs (exit 42)",
                 std::to_string(run.code) + " " + run.errors);
}

void testUnnamedTemporaries(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    Function *f = b.declareFunction("main", i64, {});
    b.beginFunction(f);
    Value *one = b.constSigned(i64, 1);
    b.ret(b.add(i64, b.add(i64, one, one), b.add(i64, one, one)));
    b.endFunction();
    std::string text = print(s.module), error;
    ParseOptions options;
    options.moduleName = "scratch";
    auto reparsed = parse(text, options, error);
    report.check(verify(s.module).empty() && reparsed && print(*reparsed) == text,
                 "name: unnamed temporaries are printed and pass the round trip", error + text);
}

// The same faulty program is built with the Builder and with .hir text; verify() must give the same message on both paths
void expectSameVerifierMessage(BuilderTestReport &report, const std::string &name, Module &built,
                               const std::string &text) {
    std::string error;
    ParseOptions options;
    options.moduleName = "scratch";
    auto parsed = parse(text, options, error);
    report.check(parsed != nullptr, name + ": the text version parsed", error);
    if (!parsed)
        return;
    auto fromBuilder = verify(built), fromText = verify(*parsed);
    bool same = !fromBuilder.empty() && fromBuilder.size() == fromText.size();
    for (size_t i = 0; same && i < fromText.size(); ++i)
        same = withoutPosition(fromBuilder[i]) == withoutPosition(fromText[i]);
    report.check(same, name + ": the Builder and .hir get the same verification message",
                 "Builder: " + (fromBuilder.empty() ? "(none)" : fromBuilder[0]) +
                     " | text: " + (fromText.empty() ? "(none)" : fromText[0]));
}

void testVerifierCatchesWhatBuilderAccepts(BuilderTestReport &report) {
    {
        Scratch s;
        Builder &b = s.builder;
        Type *i64 = b.intType(64, true);
        b.beginFunction(b.declareFunction("main", b.voidType(), {}));
        b.add(i64, b.constSigned(i64, 1), b.constSigned(i64, 2), "x");
        b.endFunction();
        expectSameVerifierMessage(report, "verifier: a block without a terminator", s.module,
                                  "func void @main() {\n  %x = add i64 1, 2\n}\n");
    }
    {
        Scratch s;
        Builder &b = s.builder;
        Type *i64 = b.intType(64, true);
        b.beginFunction(b.declareFunction("main", i64, {}));
        Var *text = b.declareUninitializedVariable(b.stringType(), "s");
        b.ret(b.stringLen(text, "l"));
        b.endFunction();
        expectSameVerifierMessage(report, "verifier: reading an unassigned uninit", s.module,
                                  "func i64 @main() {\n  var string $s = uninit\n  %l = string_len "
                                  "$s\n  ret i64 %l\n}\n");
    }
    {
        Scratch s;
        Builder &b = s.builder;
        b.beginFunction(b.declareFunction("main", b.intType(64, true), {}));
        b.retVoid();
        b.endFunction();
        expectSameVerifierMessage(report, "verifier: a return type mismatch", s.module,
                                  "func i64 @main() {\n  ret void\n}\n");
    }
    Scratch typed;
    Builder &t = typed.builder;
    Type *i64 = t.intType(64, true);
    t.beginFunction(t.declareFunction("main", i64, {}));
    t.ret(t.add(i64, t.constBool(true),
                t.constSigned(i64, 1))); // cannot be written in text; the Builder does not reject it
    t.endFunction();
    report.check(!verify(typed.module).empty(),
                 "verifier: verify() catches a bool operand in an i64 addition (cannot be written in text)");
    Scratch nulls;
    Builder &n = nulls.builder;
    n.beginFunction(n.declareFunction("main", n.voidType(), {}));
    n.declareVariable(n.intType(64, true), "x", n.constNull(n.intType(64, true)));
    n.retVoid();
    n.endFunction();
    report.check(!verify(nulls.module).empty(),
                 "verifier: verify() catches null on a non-opt type");
}

} // namespace

void runBuilderStructureTests(BuilderTestReport &report, const backend::JitOptions &options) {
    report.guard("block order", [&] { testBlockOrderAndForwardReferences(report, options); });
    report.guard("unplaced block", [&] { testUnplacedBlocks(report); });
    report.guard("operand back-patching", [&] { testOperandBackPatching(report, options); });
    report.guard("use before definition", [&] { testUseBeforeDefinition(report); });
    report.guard("initial instructions", [&] { testInitializerInstructions(report); });
    report.guard("destructor", [&] { testDestructorKeepsModuleValid(report); });
    report.guard("long block chain", [&] { testLongBlockChain(report, options); });
    report.guard("unnamed temporary", [&] { testUnnamedTemporaries(report); });
    report.guard("verifier", [&] { testVerifierCatchesWhatBuilderAccepts(report); });
}

} // namespace saqut::driver
