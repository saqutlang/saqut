// Builder bozma testleri (2/2): blok sırası ve ileri başvuru, operand doldurma, başlangıç
// komutları, yıkıcı, büyük zincir, isimsiz geçici ve "Builder yanlış IR'ı reddetmez, verify()
// yakalar" eşliği (.hir metniyle aynı mesaj).
#include "driver/BuilderTests.h"

#include "heavyir/Parser.h"

#include <algorithm>

namespace saqut::driver {

using namespace hir;

namespace {

struct Scratch {
    Module module{"scratch"};
    Builder builder{module};
};

// "7:5: mesaj" / "@main/entry: mesaj" -> "mesaj" (metin konumu ile blok adı farklı yazılır, kural
// aynıdır)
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
    b.placeBlock(whenTrue); // başvuru sırası A, C, B; yerleştirme sırası C, A, B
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
    report.check(order == "entry C A B ", "blok: sıra başvuruya değil yerleştirmeye göre", order);
    auto errors = verify(s.module);
    report.check(errors.empty(), "blok: sıra dışı yerleştirilmiş fonksiyon doğrulanır",
                 errors.empty() ? "" : errors[0]);
    auto run = runBuiltModule(s.module, options);
    report.check(run.code == 42, "blok: dallanma doğru bloğa gider (çıkış 42)",
                 std::to_string(run.code) + " " + run.errors);
}

void testUnplacedBlocks(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Function *f = b.declareFunction("main", b.voidType(), {});
    b.beginFunction(f);
    Block *ghost = b.declareBlock("hayalet");
    b.br(ghost);
    report.check(b.unplacedBlocks().size() == 1 && b.unplacedBlocks()[0] == ghost &&
                     !b.isPlaced(ghost),
                 "blok: başvurulup yerleştirilmeyen blok unplacedBlocks'ta");
    report.check(b.placeBlock(ghost) && !b.placeBlock(ghost) && b.isPlaced(ghost),
                 "blok: ikinci yerleştirme false");
    Block *forgotten = b.declareBlock("unutulan");
    b.endFunction();
    bool appended =
        !f->blocks.empty() && f->blocks.back().get() == forgotten && forgotten->insts.empty();
    report.check(appended, "blok: endFunction yerleştirilmemiş bloğu sona ekler (sahipsiz kalmaz)");
    auto errors = verify(s.module);
    report.check(!errors.empty(), "blok: terminator'sız blokları verify() yakalar");
}

void testOperandBackPatching(BuilderTestReport &report, const backend::JitOptions &options) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    Function *f = b.declareFunction("main", i64, {});
    b.beginFunction(f);
    Instruction *sum =
        b.add(i64, nullptr, nullptr, "s"); // ileri başvuru: operandlar sonra doldurulur
    b.replaceOperand(sum, 0, b.constSigned(i64, 40));
    b.replaceOperand(sum, 1, b.constSigned(i64, 2));
    b.ret(sum);
    b.endFunction();
    report.expectLogicError("operand: sınır dışı indeks",
                            [&] { b.replaceOperand(sum, 2, nullptr); });
    auto errors = verify(s.module);
    report.check(errors.empty(), "operand: replaceOperand ile doldurulan komut doğrulanır",
                 errors.empty() ? "" : errors[0]);
    auto run = runBuiltModule(s.module, options);
    report.check(run.code == 42, "operand: doldurulan operandlar çalışır (40+2 = 42)",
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
    b.replaceOperand(use, 0, definition); // kullanım tanımdan ÖNCE
    b.ret(use);
    b.endFunction();
    report.check(!verify(s.module).empty(), "operand: tanımdan önce kullanımı verify() yakalar");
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
                 "başlangıç: komut blokta değil initInsts'te");
    report.check(boxed && boxed->initInst == created && boxed->init == nullptr,
                 "başlangıç: değişken komuta bağlanır");
    b.setInsertionBlock(b.entryBlock());
    b.release(box->type, boxed);
    b.ret(b.constSigned(i64, 0));
    report.check(f->initInsts.size() == 1 && f->blocks[0]->insts.size() == 2,
                 "başlangıç: setInsertionBlock blok eklemesine döner");
    b.endFunction();
}

void testDestructorKeepsModuleValid(BuilderTestReport &report) {
    Module module("scratch");
    Function *f = nullptr;
    {
        Builder b(module);
        f = b.declareFunction("main", b.voidType(), {});
        b.beginFunction(f);
        b.br(b.declareBlock("bekleyen")); // endFunction çağrılmadan Builder yok edilir
    }
    report.check(f->blocks.size() == 2 && f->blocks[1]->name == "bekleyen",
                 "yıkıcı: açık fonksiyonun bekleyen bloğu modüle devredilir");
    report.check(!print(module).empty() && !verify(module).empty(),
                 "yıkıcı: modül yazdırılır ve doğrulayıcı sahipsiz blok görmez");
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
                 "büyük: 2000 bloklu zincir doğrulanır", errors.empty() ? "" : errors[0]);
    auto run = runBuiltModule(s.module, options);
    report.check(run.code == 42, "büyük: 2000 bloklu zincir çalışır (çıkış 42)",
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
                 "isim: isimsiz geçiciler yazdırılır ve tur testinden geçer", error + text);
}

// Aynı hatalı program Builder ve .hir metniyle kurulur; verify() iki yolda aynı mesajı vermeli
void expectSameVerifierMessage(BuilderTestReport &report, const std::string &name, Module &built,
                               const std::string &text) {
    std::string error;
    ParseOptions options;
    options.moduleName = "scratch";
    auto parsed = parse(text, options, error);
    report.check(parsed != nullptr, name + ": metin sürümü ayrıştırıldı", error);
    if (!parsed)
        return;
    auto fromBuilder = verify(built), fromText = verify(*parsed);
    bool same = !fromBuilder.empty() && fromBuilder.size() == fromText.size();
    for (size_t i = 0; same && i < fromText.size(); ++i)
        same = withoutPosition(fromBuilder[i]) == withoutPosition(fromText[i]);
    report.check(same, name + ": Builder ve .hir aynı doğrulama mesajını alır",
                 "Builder: " + (fromBuilder.empty() ? "(yok)" : fromBuilder[0]) +
                     " | metin: " + (fromText.empty() ? "(yok)" : fromText[0]));
}

void testVerifierCatchesWhatBuilderAccepts(BuilderTestReport &report) {
    {
        Scratch s;
        Builder &b = s.builder;
        Type *i64 = b.intType(64, true);
        b.beginFunction(b.declareFunction("main", b.voidType(), {}));
        b.add(i64, b.constSigned(i64, 1), b.constSigned(i64, 2), "x");
        b.endFunction();
        expectSameVerifierMessage(report, "doğrulayıcı: terminator'sız blok", s.module,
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
        expectSameVerifierMessage(report, "doğrulayıcı: atanmamış uninit okuma", s.module,
                                  "func i64 @main() {\n  var string $s = uninit\n  %l = string_len "
                                  "$s\n  ret i64 %l\n}\n");
    }
    {
        Scratch s;
        Builder &b = s.builder;
        b.beginFunction(b.declareFunction("main", b.intType(64, true), {}));
        b.retVoid();
        b.endFunction();
        expectSameVerifierMessage(report, "doğrulayıcı: dönüş tipi uyuşmazlığı", s.module,
                                  "func i64 @main() {\n  ret void\n}\n");
    }
    Scratch typed;
    Builder &t = typed.builder;
    Type *i64 = t.intType(64, true);
    t.beginFunction(t.declareFunction("main", i64, {}));
    t.ret(t.add(i64, t.constBool(true),
                t.constSigned(i64, 1))); // metinle yazılamaz; Builder reddetmez
    t.endFunction();
    report.check(!verify(typed.module).empty(),
                 "doğrulayıcı: i64 toplamada bool operandı (metinle yazılamaz) verify() yakalar");
    Scratch nulls;
    Builder &n = nulls.builder;
    n.beginFunction(n.declareFunction("main", n.voidType(), {}));
    n.declareVariable(n.intType(64, true), "x", n.constNull(n.intType(64, true)));
    n.retVoid();
    n.endFunction();
    report.check(!verify(nulls.module).empty(),
                 "doğrulayıcı: opt olmayan tipte null verify() yakalar");
}

} // namespace

void runBuilderStructureTests(BuilderTestReport &report, const backend::JitOptions &options) {
    report.guard("blok sırası", [&] { testBlockOrderAndForwardReferences(report, options); });
    report.guard("yerleştirilmemiş blok", [&] { testUnplacedBlocks(report); });
    report.guard("operand doldurma", [&] { testOperandBackPatching(report, options); });
    report.guard("tanımdan önce kullanım", [&] { testUseBeforeDefinition(report); });
    report.guard("başlangıç komutları", [&] { testInitializerInstructions(report); });
    report.guard("yıkıcı", [&] { testDestructorKeepsModuleValid(report); });
    report.guard("uzun blok zinciri", [&] { testLongBlockChain(report, options); });
    report.guard("isimsiz geçici", [&] { testUnnamedTemporaries(report); });
    report.guard("doğrulayıcı", [&] { testVerifierCatchesWhatBuilderAccepts(report); });
}

} // namespace saqut::driver
