// HeavyIR Builder testleri: eşdeğerlik (Builder ile kurulan program == tests/hir/*.hir) ve tur
// testi. Bozma testleri BuilderMisuseTests.cpp ve BuilderStructureTests.cpp'dedir. Bkz. issue #310,
// HANDOFF #44.
#include "driver/BuilderTests.h"

#include "driver/HirDriver.h"
#include "heavyir/Parser.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SAQUT_SOURCE_DIR
#define SAQUT_SOURCE_DIR "."
#endif

namespace saqut::driver {

namespace fs = std::filesystem;
using namespace hir;

void BuilderTestReport::check(bool passed, const std::string &name, const std::string &detail) {
    ++count;
    if (passed)
        return;
    ++failures;
    std::printf("  [FAIL] builder: %s\n         %s\n", name.c_str(), detail.c_str());
    std::fflush(stdout); // süreç çökerse bile başarısız kontrol görünsün
}

void BuilderTestReport::guard(const std::string &name, const std::function<void()> &body) {
    try {
        body();
    } catch (const std::exception &exception) {
        check(false, name + ": beklenmeyen istisna", exception.what());
    }
}

void BuilderTestReport::expectLogicError(const std::string &name,
                                         const std::function<void()> &action) {
    bool threw = false;
    try {
        action();
    } catch (const std::logic_error &) {
        threw = true;
    }
    check(threw, name, "std::logic_error fırlatılmalıydı");
}

BuilderRunResult runBuiltModule(const Module &module, const backend::JitOptions &options) {
    std::FILE *outputFile = std::tmpfile(), *errorFile = std::tmpfile();
    std::fflush(stdout);
    std::fflush(stderr);
    pid_t child = fork();
    if (child == 0) {
        dup2(fileno(outputFile), 1);
        dup2(fileno(errorFile), 2);
        int code = runModule(module, options, false, false, {});
        std::fflush(stdout);
        std::fflush(stderr);
        _exit(code);
    }
    int status = 0;
    waitpid(child, &status, 0);
    auto slurp = [](std::FILE *file) {
        std::string text;
        std::fseek(file, 0, SEEK_SET);
        char buffer[4096];
        size_t got;
        while ((got = std::fread(buffer, 1, sizeof buffer, file)) > 0)
            text.append(buffer, got);
        std::fclose(file);
        return text;
    };
    BuilderRunResult result;
    result.code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    result.output = slurp(outputFile);
    result.errors = slurp(errorFile);
    return result;
}

namespace {

std::unique_ptr<Module> parseExpected(const std::string &fileName, std::string &error) {
    fs::path path = fs::path(SAQUT_SOURCE_DIR) / "tests" / "hir" / fileName;
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = path.string() + ": okunamadı";
        return nullptr;
    }
    std::stringstream text;
    text << input.rdbuf();
    ParseOptions parseOptions;
    parseOptions.moduleName = fileName;
    auto module = parse(text.str(), parseOptions, error);
    if (!module)
        return nullptr;
    auto errors = verify(*module);
    if (!errors.empty()) {
        error = errors[0];
        return nullptr;
    }
    return module;
}

std::string firstDifference(const std::string &expected, const std::string &actual) {
    size_t i = 0;
    while (i < expected.size() && i < actual.size() && expected[i] == actual[i])
        ++i;
    auto lineAt = [](const std::string &text, size_t at) {
        size_t begin = text.rfind('\n', at ? at - 1 : 0);
        begin = begin == std::string::npos ? 0 : begin + 1;
        return text.substr(begin, text.find('\n', at) - begin);
    };
    return "ilk fark bayt " + std::to_string(i) + ": beklenen '" + lineAt(expected, i) +
           "', alınan '" + lineAt(actual, i) + "'";
}

// Builder modülü == dosyadan ayrıştırılan modül: metin, doğrulama, tur testi ve çalıştırma çıktısı
void compareWithFile(BuilderTestReport &report, const backend::JitOptions &options,
                     const std::string &fileName, std::unique_ptr<Module> built) {
    std::string error;
    auto expected = parseExpected(fileName, error);
    report.check(expected != nullptr, fileName + ": beklenen .hir ayrıştırıldı", error);
    if (!expected)
        return;
    auto errors = verify(*built);
    report.check(errors.empty(), fileName + ": Builder modülü doğrulamadan geçer",
                 errors.empty() ? "" : errors[0]);
    std::string builtText = print(*built), expectedText = print(*expected);
    report.check(builtText == expectedText, fileName + ": Builder çıktısı .hir ile aynı metin",
                 firstDifference(expectedText, builtText));

    std::string roundTripError;
    ParseOptions parseOptions;
    parseOptions.moduleName = built->name;
    auto reparsed = parse(builtText, parseOptions, roundTripError);
    report.check(reparsed && print(*reparsed) == builtText,
                 fileName + ": Builder modülü tur testi (print->parse->print)", roundTripError);

    BuilderRunResult builtRun = runBuiltModule(*built, options),
                     expectedRun = runBuiltModule(*expected, options);
    report.check(builtRun.code == 0 && builtRun.code == expectedRun.code,
                 fileName + ": JIT çıkış kodu aynı (0, sızıntı yok)",
                 "Builder " + std::to_string(builtRun.code) + ", .hir " +
                     std::to_string(expectedRun.code) + ": " + builtRun.errors);
    report.check(!builtRun.output.empty() && builtRun.output == expectedRun.output,
                 fileName + ": JIT çıktısı aynı",
                 "Builder '" + builtRun.output + "', .hir '" + expectedRun.output + "'");
}

} // namespace

int builderTests(const backend::JitOptions &options) {
    BuilderTestReport report;
    runBuilderMisuseTests(report); // önce küçük doğrudan testler: çöken mutasyonda da hangi kuralın
                                   // bozulduğu görünsün
    report.guard("fib.hir",
                 [&] { compareWithFile(report, options, "fib.hir", buildFibProgram()); });
    report.guard("structs.hir",
                 [&] { compareWithFile(report, options, "structs.hir", buildStructsProgram()); });
    report.guard("strings.hir",
                 [&] { compareWithFile(report, options, "strings.hir", buildStringsProgram()); });
    report.guard("list.hir",
                 [&] { compareWithFile(report, options, "list.hir", buildListProgram()); });
    report.guard("uninit_branch.hir", [&] {
        compareWithFile(report, options, "uninit_branch.hir", buildUninitBranchProgram());
    });
    runBuilderStructureTests(report, options);
    std::printf("builder testleri: %d/%d geçti\n", report.count - report.failures, report.count);
    return report.failures;
}

} // namespace saqut::driver
