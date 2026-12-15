// HeavyIR Builder testleri (issue #310): Builder ile elle kurulan programlar tests/hir/*.hir ile
// aynı metni ve aynı çıktıyı vermeli; API'yi bozmaya çalışan testler
// (BuilderMisuseTests/BuilderStructureTests).
#pragma once

#include "backend/Jit.h"
#include "heavyir/Builder.h"

#include <functional>
#include <memory>
#include <string>

namespace saqut::driver {

// Test sayacı: başarısız olan her kontrol adıyla ve ayrıntısıyla yazdırılır
struct BuilderTestReport {
    int count = 0;
    int failures = 0;
    void check(bool passed, const std::string &name, const std::string &detail = "");
    // action std::logic_error fırlatmalı (API yanlış kullanımı)
    void expectLogicError(const std::string &name, const std::function<void()> &action);
    // Test grubunu çalıştır; beklenmeyen istisna süreci öldürmez, başarısız kontrol olarak
    // kaydedilir
    void guard(const std::string &name, const std::function<void()> &body);
};

struct BuilderRunResult {
    int code = -1;
    std::string output;
    std::string errors;
};

// Modülü ayrı süreçte JIT'le çalıştır (panic ve sızıntı süreci öldürebilir); stdout/stderr
// yakalanır
BuilderRunResult runBuiltModule(const hir::Module &module, const backend::JitOptions &options);

// tests/hir karşılıkları (BuilderTestPrograms.cpp)
std::unique_ptr<hir::Module> buildFibProgram();
std::unique_ptr<hir::Module> buildStructsProgram();
std::unique_ptr<hir::Module> buildStringsProgram();
std::unique_ptr<hir::Module> buildListProgram();
std::unique_ptr<hir::Module> buildUninitBranchProgram();

void runBuilderMisuseTests(BuilderTestReport &report);
void runBuilderStructureTests(BuilderTestReport &report, const backend::JitOptions &options);

// Başarısız test sayısını döner
int builderTests(const backend::JitOptions &options);

} // namespace saqut::driver
