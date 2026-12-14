#include "driver/SqtDriver.h"

#include "driver/HirDriver.h"
#include "frontend0/Fe0.h"

#include "heavyir/Lower.h"
#include "lightir/IR.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <regex>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SAQUT_SOURCE_DIR
#define SAQUT_SOURCE_DIR "."
#endif

namespace saqut::driver {

namespace fs = std::filesystem;

static bool readAll(const std::string &path, std::string &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

int sqtMain(const std::string &cmd, const char *file, const backend::JitOptions &opts, bool dumpLIR, bool timing,
            int emitHir, const char *outPath, const std::vector<std::string> &progArgs) {
    std::string src;
    if (!readAll(file, src)) { std::fprintf(stderr, "%s: okunamadı\n", file); return 1; }
    auto r = fe0::compile(file, src);
    if (!r.mod) { std::fprintf(stderr, "%s\n", r.error.c_str()); return 1; }
    if (emitHir == 1) { // --emit-hir: frontend çıktısı (rc-opt öncesi)
        std::fputs(hir::print(*r.mod).c_str(), stdout);
        return 0;
    }
    auto st = applyRcOpt(*r.mod, opts);
    if (emitHir == 2) { // --emit-hir=after-rcopt
        std::printf("; rc-opt: kural A (bitişik) %u çift, kural B (güvenli aralık) %u çift silindi%s\n", st.adjacent, st.interval,
                    opts.optLevel < 1 || !opts.rcOpt ? " (geçiş kapalı: -O0 veya --no-rc-opt)" : "");
        std::fputs(hir::print(*r.mod).c_str(), stdout);
        return 0;
    }
    if (cmd == "run") return runModule(*r.mod, opts, dumpLIR, timing, progArgs);
    return buildModule(*r.mod, opts, outPath ? outPath : fs::path(file).stem().string());
}

// ================================================================ tests/sqt testleri
namespace {

struct Directives {
    std::vector<std::string> out, args, nocall, nocallStrict;
    std::string panic, error;
    std::vector<std::string> lldbBp, lldbExpect; // LLDB_BP: satır, LLDB_BEKLE: sırayla aranan metin
};
Directives directives(const std::string &text) {
    Directives d;
    std::istringstream in(text);
    std::string line;
    auto tag = [&](const char *t, std::string &v) {
        size_t n = std::strlen(t);
        if (line.compare(0, n, t) == 0) { v = line.substr(n); return true; }
        return false;
    };
    while (std::getline(in, line)) {
        std::string v;
        if (tag("// CIKTI: ", v)) d.out.push_back(v);
        else if (line == "// CIKTI:") d.out.push_back("");
        else if (tag("// ARG: ", v)) d.args.push_back(v);
        else if (tag("// CAGRISIZ: ", v)) d.nocall.push_back(v);
        else if (tag("// CAGRISIZ_KESIN: ", v)) d.nocallStrict.push_back(v);
        else if (tag("// LLDB_BP: ", v)) d.lldbBp.push_back(v);
        else if (tag("// LLDB_BEKLE: ", v)) d.lldbExpect.push_back(v);
        else if (tag("// PANIC: ", v)) d.panic = v;
        else if (tag("// HATA: ", v)) d.error = v;
    }
    return d;
}

struct Run {
    int code = -1;
    std::string out, err;
};
std::string slurp(std::FILE *f) {
    std::string s;
    std::fseek(f, 0, SEEK_SET);
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    std::fclose(f);
    return s;
}
// fn çocuk süreçte çalışır; stdout/stderr yakalanır
template <typename Fn> Run isolated(Fn fn) {
    std::FILE *fo = std::tmpfile(), *fe = std::tmpfile();
    std::fflush(stdout);
    std::fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fileno(fo), 1);
        dup2(fileno(fe), 2);
        alarm(60); // bozuk RC yığını sonsuz döngüye sokabilir (mutasyon testleri): takılırsa SIGALRM ile öldür
        int c = fn();
        std::fflush(stdout);
        std::fflush(stderr);
        _exit(c);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    Run r;
    r.code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    r.out = slurp(fo);
    r.err = slurp(fe);
    return r;
}
std::vector<std::string> splitLines(const std::string &s) {
    std::vector<std::string> v;
    std::istringstream in(s);
    std::string l;
    while (std::getline(in, l)) v.push_back(l);
    return v;
}
std::vector<fs::path> listSqt(const fs::path &dir) {
    std::vector<fs::path> v;
    if (fs::exists(dir))
        for (auto &e : fs::directory_iterator(dir))
            if (e.path().extension() == ".sqt") v.push_back(e.path());
    std::sort(v.begin(), v.end());
    return v;
}

} // namespace

int sqtTests(const backend::JitOptions &opts) {
    int fails = 0, count = 0, runs = 0, neg = 0;
    unsigned rcPairs = 0;
    auto check = [&](bool ok, const std::string &what, const std::string &detail) {
        ++count;
        if (!ok) {
            ++fails;
            std::printf("  [FAIL] %s\n         %s\n", what.c_str(), detail.c_str());
        }
    };
    fs::path root(SAQUT_SOURCE_DIR);
    const bool fast = std::getenv("SQT_FAST") != nullptr;
    fs::path tmp = fs::temp_directory_path() / ("saqut-sqt-" + std::to_string(getpid()));
    fs::create_directories(tmp);

    for (auto &path : listSqt(root / "tests" / "sqt")) {
        std::string name = path.filename().string(), text;
        readAll(path.string(), text);
        auto d = directives(text);
        auto r = fe0::compile(path.string(), text);
        if (!r.mod) { check(false, name + " derleme", r.error); continue; }

        // alan erişimi vb. için çağrısızlık: indirgenmiş LightIR'da izinli çağrılar dışında call yok
        if (!d.nocall.empty() || !d.nocallStrict.empty()) {
            hir::LowerOptions lo;
            auto lm = hir::lower(*r.mod, lo);
            auto lerrs = lir::verify(*lm);
            check(lerrs.empty(), name + " indirgenmiş LightIR doğrulaması", lerrs.empty() ? "" : lerrs[0]);
            auto scan = [&](const std::string &fn, bool strict) {
                auto *lf = lm->getFunction("u_" + fn);
                std::string bad;
                int calls = 0;
                if (lf)
                    for (auto &bb : lf->blocks)
                        for (auto &I : bb->insts)
                            if (I->op == lir::Opcode::Call || I->op == lir::Opcode::CallIndirect) {
                                std::string cn = I->callee ? I->callee->name : "?";
                                if (cn == "rt_panic" || (!strict && cn == "rt_release_dead")) continue;
                                ++calls;
                                bad += " " + cn;
                            }
                check(lf && calls == 0, name + ": " + fn + (strict ? " (kesin)" : "") + " indirgenmiş LightIR'da çağrısız (yalnızca rt_panic" + (strict ? "" : ", rt_release_dead") + ")",
                      lf ? std::to_string(calls) + " çağrı:" + bad : "fonksiyon yok");
            };
            for (auto &f : d.nocall) scan(f, false);
            for (auto &f : d.nocallStrict) scan(f, true);
        }

        auto verifyRun = [&](const Run &run, const std::string &mode) {
            ++runs;
            if (!d.panic.empty()) {
                check(run.code == 101 && run.err.find(d.panic) != std::string::npos, name + " [" + mode + "] panic beklenir",
                      "çıkış " + std::to_string(run.code) + ", stderr: " + run.err);
                return;
            }
            check(run.code == 0, name + " [" + mode + "] çıkış 0, sızıntı yok", "çıkış " + std::to_string(run.code) + ", stderr: " + run.err);
            auto got = splitLines(run.out);
            std::string diff;
            for (size_t k = 0; k < std::max(got.size(), d.out.size()); ++k) {
                std::string g = k < got.size() ? got[k] : "<yok>", w = k < d.out.size() ? d.out[k] : "<yok>";
                if (g != w) { diff = "satır " + std::to_string(k + 1) + ": beklenen '" + w + "', alınan '" + g + "'"; break; }
            }
            check(diff.empty(), name + " [" + mode + "] çıktı", diff);
        };

        // Varsayılan hat (-O3): rc-opt açık. Eşdeğerlik: aynı program rc-opt kapalı (--no-rc-opt) koşulduğunda çıktı, çıkış kodu
        // (3 = sızıntı) ve (panic'te) stderr birebir aynı olmalı. JIT (-O3 rc-opt'lu, -O3 rc-opt'suz, -O0), AOT (-O3 rc-opt'lu)
        auto ro = fe0::compile(path.string(), text);
        if (!ro.mod) { check(false, name + " derleme (rc-opt kopyası)", ro.error); continue; }
        auto rst = applyRcOpt(*ro.mod, opts);
        auto rv = hir::verify(*ro.mod);
        check(rv.empty(), name + " rc-opt sonrası HeavyIR doğrulaması", rv.empty() ? "" : rv[0]);
        rcPairs += rst.pairs();
        Run on = isolated([&] { return runModule(*ro.mod, opts, false, false, d.args); });
        verifyRun(on, "JIT");
        if (fast) continue; // SQT_FAST=1: yalnızca JIT -O3 (mutasyon taraması için hızlı mod)
        backend::JitOptions noRc = opts;
        noRc.rcOpt = false;
        Run off = isolated([&] { return runModule(*r.mod, noRc, false, false, d.args); });
        verifyRun(off, "JIT --no-rc-opt");
        check(on.code == off.code && on.out == off.out && (d.panic.empty() || on.err == off.err),
              name + " rc-opt açık/kapalı eşdeğer (" + std::to_string(rst.pairs()) + " çift silindi)",
              "çıkış " + std::to_string(off.code) + " -> " + std::to_string(on.code) + (on.out != off.out ? ", stdout farklı" : ""));
        backend::JitOptions o0 = opts;
        o0.optLevel = 0;
        verifyRun(isolated([&] { return runModule(*r.mod, o0, false, false, d.args); }), "JIT -O0");
        std::string bin = (tmp / path.stem()).string();
        int br = buildModule(*ro.mod, opts, bin);
        check(br == 0, name + " AOT derleme", "çıkış " + std::to_string(br));
        if (br == 0) {
            verifyRun(isolated([&] {
                std::vector<const char *> av{bin.c_str()};
                for (auto &a : d.args) av.push_back(a.c_str());
                av.push_back(nullptr);
                execv(bin.c_str(), const_cast<char *const *>(av.data()));
                return 127;
            }), "AOT");
        }
    }

    // ---- lldb: .sqt satırlarında durma ve değişkenleri kaynak adlarıyla gösterme (AOT ve JIT)
    for (auto &path : listSqt(root / "tests" / "sqt")) {
        std::string name = path.filename().string(), text;
        readAll(path.string(), text);
        auto d = directives(text);
        if (d.lldbBp.empty() || fast) continue;
        if (std::system("command -v lldb >/dev/null 2>&1") != 0) {
            check(false, name + " lldb", "lldb bulunamadı: ZORUNLU bağımlılık (sudo pacman -S lldb)");
            continue;
        }
        auto r = fe0::compile(path.string(), text);
        if (!r.mod) { check(false, name + " lldb derleme", r.error); continue; }
        backend::JitOptions dopts = opts;
        dopts.debugger = true;
        dopts.optLevel = 0;
        std::string bin = (tmp / (path.stem().string() + "_dbg")).string();
        check(buildModule(*r.mod, dopts, bin) == 0, name + " AOT -g -O0 derleme", "");
        for (bool jit : {false, true}) {
            std::string script = (tmp / "x.lldb").string();
            {
                std::ofstream sc(script);
                if (jit) sc << "settings set plugin.jit-loader.gdb.enable on\n";
                for (auto &b : d.lldbBp) sc << "breakpoint set -f " << path.filename().string() << " -l " << b << "\n";
                sc << "run\nframe variable\nbt\n";
            }
            std::string cmd = "timeout 120 lldb -b -s '" + script + "' -- ";
            if (jit) cmd += "'" + std::string(SAQUT_SOURCE_DIR) + "/build/saqut' run '" + path.string() + "' --debug -O0";
            else cmd += "'" + bin + "'";
            cmd += " 2>&1";
            std::string out;
            if (std::FILE *f = popen(cmd.c_str(), "r")) {
                char buf[4096];
                size_t n;
                while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
                pclose(f);
            }
            size_t pos = 0;
            std::string missing;
            for (auto &e : d.lldbExpect) {
                size_t q = out.find(e, pos);
                if (q == std::string::npos) { missing = e; break; }
                pos = q;
            }
            check(missing.empty(), name + (jit ? " lldb JIT" : " lldb AOT") + ": .sqt satırında durur, değişkenler kaynak adlarıyla",
                  "bulunamadı: '" + missing + "'\n" + out);
        }
    }

    for (auto &path : listSqt(root / "tests" / "sqt-neg")) {
        std::string name = path.filename().string(), text;
        readAll(path.string(), text);
        auto d = directives(text);
        auto r = fe0::compile(path.string(), text);
        ++neg;
        std::regex fmt("^" + std::regex_replace(path.string(), std::regex(R"([.^$|()\[\]{}*+?\\])"), "\\$&") + R"(:[0-9]+:[0-9]+: .+)");
        bool okFmt = !r.mod && std::regex_match(r.error, fmt);
        check(!r.mod && okFmt && !d.error.empty() && r.error.find(d.error) != std::string::npos, "negatif: " + name,
              "beklenen: '" + d.error + "'  alınan: '" + (r.mod ? std::string("(hata yok)") : r.error) + "'");
    }
    fs::remove_all(tmp);
    std::printf("sqt testleri: %d/%d geçti (%d çalıştırma, %d negatif; rc-opt: %u çift silindi)\n", count - fails, count, runs, neg, rcPairs);
    return fails;
}

} // namespace saqut::driver
