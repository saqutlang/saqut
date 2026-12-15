// Builder bozma testleri (1/2): adlar, durum makinesi, komut önkoşulları, konum ve sabit sınırları.
// Sözleşme (Builder.h): yinelenen ad -> nullptr; API yanlış kullanımı -> std::logic_error.
#include "driver/BuilderTests.h"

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
                     std::string("ad: ayrılmış tip adı '") + reserved + "' reddedilir");
    for (const char *allowed : {"i", "u", "I64", "i64x", "_i8", "Node"})
        report.check(s.builder.declareStruct(allowed) != nullptr,
                     std::string("ad: '") + allowed + "' ayrılmış değildir");
    report.check(s.builder.declareObject("Node") == nullptr,
                 "ad: struct olarak varolan ad obj olarak tekrar tanımlanamaz");
    report.check(s.builder.declareStruct("Node") == nullptr,
                 "ad: aynı struct iki kez tanımlanamaz");
    Type *i64 = s.builder.intType(64, true);
    report.check(s.builder.declareFunction("f", i64, {}) != nullptr &&
                     s.builder.declareFunction("f", i64, {}) == nullptr,
                 "ad: fonksiyon tekrarı nullptr");
    report.check(s.builder.declareExternFunction("f", i64, {}) == nullptr,
                 "ad: extern ile aynı ada fonksiyon tekrarı nullptr");
    report.expectLogicError("ad: parametre adı sayısı uyuşmazsa logic_error",
                            [&] { s.builder.declareFunction("g", i64, {i64, i64}, {"a"}); });
    TypeDef *twice = s.builder.declareStruct("Twice");
    report.check(s.builder.addField(twice, "a", i64) == 0 && s.builder.addField(twice, "b", i64) == 1,
                 "ad: alan indeksleri sırayla verilir");
    report.check(s.builder.addField(twice, "a", s.builder.boolType()) == -1, "ad: yinelenen alan adı -1 döner");
    report.check(twice->fields.size() == 2 && twice->fields[0].type == i64,
                 "ad: reddedilen alan eklenmez ve ilk alan değişmez");
    report.check(s.builder.addField(twice, "A", i64) == 2, "ad: alan adları büyük/küçük harfe duyarlıdır");
    Function *unnamed = s.builder.declareFunction("h", i64, {i64, i64});
    report.check(unnamed && unnamed->params[0]->name.empty(),
                 "ad: parametre adları boş bırakılabilir");
}

void testVariableAndBlockNames(BuilderTestReport &report) {
    Scratch s;
    Type *i64 = s.builder.intType(64, true);
    Function *f = s.builder.declareFunction("f", i64, {});
    s.builder.beginFunction(f);
    report.check(s.builder.declareVariable(i64, "x", s.builder.constSigned(i64, 0)) != nullptr,
                 "ad: ilk değişken tanımlanır");
    report.check(s.builder.declareVariable(i64, "x", s.builder.constSigned(i64, 1)) == nullptr,
                 "ad: değişken tekrarı nullptr");
    report.check(s.builder.declareUninitializedVariable(i64, "x") == nullptr,
                 "ad: uninit değişken tekrarı nullptr");
    report.check(f->vars.size() == 1, "ad: reddedilen değişken fonksiyona eklenmedi",
                 std::to_string(f->vars.size()));
    report.check(s.builder.declareBlock("entry") == s.builder.entryBlock(),
                 "ad: 'entry' adı entry bloğunu bulur");
    report.check(s.builder.appendBlock("entry") == nullptr,
                 "ad: entry bloğu ikinci kez yerleştirilemez");
    report.check(s.builder.appendBlock("b") != nullptr && s.builder.appendBlock("b") == nullptr,
                 "ad: blok tekrarı nullptr");
    report.check(s.builder.findVariable("x") != nullptr && s.builder.findVariable("y") == nullptr,
                 "ad: findVariable");
    s.builder.endFunction();
}

void testStateMachine(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    Type *i64 = b.intType(64, true);
    report.expectLogicError("durum: açık fonksiyon yokken komut",
                            [&] { b.add(i64, nullptr, nullptr); });
    report.expectLogicError("durum: açık fonksiyon yokken blok", [&] { b.declareBlock("x"); });
    report.expectLogicError("durum: açık fonksiyon yokken değişken",
                            [&] { b.declareVariable(i64, "x", nullptr); });
    report.expectLogicError("durum: açık fonksiyon yokken endFunction", [&] { b.endFunction(); });
    Function *f = b.declareFunction("f", i64, {});
    Function *g = b.declareFunction("g", i64, {});
    Function *external = b.declareExternFunction("e", i64, {});
    report.expectLogicError("durum: extern fonksiyona gövde kurulamaz",
                            [&] { b.beginFunction(external); });
    b.beginFunction(f);
    report.expectLogicError("durum: ikinci beginFunction", [&] { b.beginFunction(g); });
    b.ret(b.constSigned(i64, 0));
    b.endFunction();
    report.expectLogicError("durum: gövdesi kurulmuş fonksiyon yeniden açılamaz",
                            [&] { b.beginFunction(f); });
    b.beginFunction(g);
    Block *foreign = f->blocks[0].get();
    report.expectLogicError("durum: başka fonksiyonun bloğu ekleme noktası olamaz",
                            [&] { b.setInsertionBlock(foreign); });
    b.ret(b.constSigned(i64, 0));
    b.endFunction();
    report.check(verify(s.module).empty(), "durum: reddedilen çağrılar modülü bozmadı",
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
    report.expectLogicError("komut: binary(Neg) logic_error",
                            [&] { b.binary(Op::Neg, i64, x, x); });
    report.expectLogicError("komut: binary(Not) logic_error",
                            [&] { b.binary(Op::Not, i64, x, x); });
    report.expectLogicError("komut: unary(Add) logic_error", [&] { b.unary(Op::Add, i64, x); });
    report.expectLogicError("komut: compare(Add) logic_error",
                            [&] { b.compare(Op::Add, i64, x, x); });
    report.expectLogicError("komut: fieldGet negatif alan indeksi",
                            [&] { b.fieldGet(pair->type, x, -1); });
    report.expectLogicError("komut: fieldGet taşan alan indeksi",
                            [&] { b.fieldGet(pair->type, x, 1); });
    report.expectLogicError("komut: fieldGet alanı olmayan tip (i64)",
                            [&] { b.fieldGet(i64, x, 0); });
    report.expectLogicError("komut: fieldGet null tip", [&] { b.fieldGet(nullptr, x, 0); });
    report.expectLogicError("komut: debug alan indeksi taşarsa",
                            [&] { b.setFieldDebugName(pair, 1, "x"); });
    Instruction *blockInstruction = b.add(i64, x, x);
    report.expectLogicError("komut: blok komutu $değişken başlangıcı olamaz",
                            [&] { b.declareVariableFrom(i64, "v", blockInstruction); });
    report.check(f->blocks[0]->insts.size() == 1, "komut: reddedilen çağrılar komut eklemedi",
                 std::to_string(f->blocks[0]->insts.size()));
    for (Op op : {Op::Add, Op::Sub, Op::Mul, Op::Div, Op::Rem, Op::AddWrap, Op::SubWrap,
                  Op::MulWrap, Op::And, Op::Or, Op::Xor, Op::Shl, Op::Shr})
        report.check(b.binary(op, i64, x, x)->op == op,
                     std::string("komut: binary(") + opName(op) + ") kabul edilir");
    for (Op op : {Op::Eq, Op::Ne, Op::Lt, Op::Le, Op::Gt, Op::Ge})
        report.check(b.compare(op, i64, x, x)->type->isBool(),
                     std::string("komut: compare(") + opName(op) + ") bool döner");
    b.ret(x);
    b.endFunction();
}

// struct_new/obj_new: fieldOrder ve operandlar, verilen alan sırasını (metindeki sırayı) korur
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
    report.check(created->fieldOrder == std::vector<int>({1, 0}) &&
                     created->ops == std::vector<Value *>({two, one}),
                 "komut: struct_new alan sırası ve operandlar verilen sırayla saklanır");
    Var *target = b.declareVariable(i64, "t", one);
    Instruction *assigned = b.assignTo(b.add(i64, one, two, "gecici"), target);
    report.check(assigned->dest == target && assigned->name.empty(),
                 "komut: assignTo sonucu $değişkene yönlendirir ve %geçici adını siler");
    Instruction *empty = b.structNew(pair->type, {});
    report.check(empty->fieldOrder.empty() && empty->ops.empty(),
                 "komut: alansız struct_new (boş liste) kabul edilir");
    b.retVoid();
    b.endFunction();
}

void testLocations(BuilderTestReport &report) {
    Scratch s;
    Builder &b = s.builder;
    unsigned file = b.addFile("a.sqt");
    report.check(file == 1 && b.addFile("a.sqt") == 1 && b.addFile("b.sqt") == 2,
                 "konum: dosya numaraları 1 tabanlı, aynı yol aynı numara");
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
                 "konum: geçerli konum komuta iliştirilir");
    report.check(v->loc.line == 5, "konum: geçerli konum $değişkene iliştirilir");
    report.check(unlocated->loc.line == 9 && unlocated->loc.valid(),
                 "konum: setLocation sonradan üzerine yazar");
    report.check(initializer->loc.line == 6, "konum: başlangıç komutuna da iliştirilir");
    Instruction *after = b.add(i64, x, x);
    report.check(after->loc.line == 6,
                 "konum: temizlenmedikçe kalıcıdır (sonraki komuta da iliştirilir)");
    b.clearCurrentLocation();
    report.check(!b.add(i64, x, x)->loc.valid(), "konum: clearCurrentLocation sonrası konumsuz");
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
                 "sabit: constSigned(i8, -1) tip genişliğinde bit desenidir (0xFF)");
    auto *wide = static_cast<ConstInt *>(b.constSigned(b.intType(64, true), INT64_MIN));
    report.check(wide->value == (u128)1 << 63, "sabit: constSigned 64 bit değeri kırpmaz");
    std::string text = print(s.module);
    for (const char *expected : {"-9223372036854775808", "18446744073709551615", "-128", " 255",
                                 "0.10000000000000001", "true"})
        report.check(text.find(expected) != std::string::npos,
                     std::string("sabit: sınır değeri '") + expected + "' yazdırılır", text);
    auto errors = verify(s.module);
    report.check(errors.empty(), "sabit: sınır değerli modül doğrulanır",
                 errors.empty() ? "" : errors[0]);
    std::string error;
    ParseOptions options;
    options.moduleName = "scratch";
    auto reparsed = parse(text, options, error);
    report.check(reparsed && print(*reparsed) == text,
                 "sabit: sınır değerleri ve kaçışlı string tur testinden geçer", error);
}

} // namespace

void runBuilderMisuseTests(BuilderTestReport &report) {
    report.guard("adlar", [&] { testReservedAndDuplicateNames(report); });
    report.guard("değişken ve blok adları", [&] { testVariableAndBlockNames(report); });
    report.guard("durum makinesi", [&] { testStateMachine(report); });
    report.guard("komut önkoşulları", [&] { testCommandPreconditions(report); });
    report.guard("alan sırası", [&] { testNewFieldOrder(report); });
    report.guard("konum", [&] { testLocations(report); });
    report.guard("sabit sınırları", [&] { testConstantExtremes(report); });
}

} // namespace saqut::driver
