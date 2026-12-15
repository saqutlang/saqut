#include "driver/HirDriver.h"

#include "heavyir/Lower.h"
#include "heavyir/Parser.h"
#include "lightir/Builder.h"
#include "lightir/IR.h"
#include "lightir/Parser.h"
#include "runtime/rt.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <fcntl.h>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SAQUT_RT_LIB
#define SAQUT_RT_LIB "libsaqutrt.a"
#endif
#ifndef SAQUT_SOURCE_DIR
#define SAQUT_SOURCE_DIR "."
#endif

namespace saqut::driver {

namespace fs = std::filesystem;

namespace {

bool readFile(const std::string &path, std::string &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

// Ayrıştır + doğrula. Hata varsa ilkini `err`e yazar ("dosya:satır:sütun: mesaj").
std::unique_ptr<hir::Module> load(const std::string &path, std::string &err, std::vector<std::string> *allErrs = nullptr) {
    std::string text;
    if (!readFile(path, text)) { err = path + ": okunamadı"; return nullptr; }
    hir::ParseOptions po;
    po.moduleName = fs::path(path).filename().string();
    std::string perr;
    auto m = hir::parse(text, po, perr);
    if (!m) { err = path + ":" + perr; return nullptr; }
    auto errs = hir::verify(*m);
    if (!errs.empty()) {
        err = path + ":" + errs[0];
        if (allErrs)
            for (auto &e : errs) allErrs->push_back(path + ":" + e);
        return nullptr;
    }
    return m;
}

// İndir + LightIR'ı doğrula (indirgeme hatası = derleyici hatası)
std::unique_ptr<lir::Module> lowerChecked(const hir::Module &m, std::string &err, bool debug = false) {
    hir::LowerOptions lo;
    lo.debug = debug;
    auto lm = hir::lower(m, lo);
    auto errs = lir::verify(*lm);
    if (!errs.empty()) {
        err = "indirgeme hatası (LightIR doğrulanamadı): " + errs[0];
        return nullptr;
    }
    return lm;
}

// Modülü JIT'le, @main'i çağır, sızıntı kontrolü yap. Çıkış kodu döner.
// @main'i verilen stack boyutunda ayrı bir thread'de çalıştır (goroutine benzetimi)
struct MainCall {
    void *fp;
    bool isVoid;
    int64_t ret = 0;
};
void *mainThunk(void *p) {
    auto *c = static_cast<MainCall *>(p);
    if (c->isVoid) reinterpret_cast<void (*)()>(c->fp)();
    else c->ret = reinterpret_cast<int64_t (*)()>(c->fp)();
    return nullptr;
}

// rtChecks: runtime debug denetimi (her heap nesnesinin desc sürümü/türü doğumda ve ölümde doğrulanır)
int execute(const hir::Module &m, const backend::JitOptions &opts, bool dumpLIR, bool timing, unsigned stackKB = 0,
            bool rtChecks = false) {
    rt::setDebugChecks(rtChecks);
    auto t0 = std::chrono::steady_clock::now();
    std::string err;
    auto lm = lowerChecked(m, err, opts.debugger);
    if (!lm) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    if (dumpLIR) std::fputs(lir::print(*lm).c_str(), stdout);
    auto *mainFn = m.getFunction("main");
    if (!mainFn || mainFn->isExtern || !mainFn->params.empty() ||
        !(mainFn->retType->isVoid() || (mainFn->retType->isInt() && mainFn->retType->bits == 64))) {
        std::fprintf(stderr, "saqut: @main tanımı yok (beklenen: func i64 @main() veya func void @main())\n");
        return 1;
    }
    auto jit = backend::Jit::create(opts, err);
    bool ok = (bool)jit;
    for (auto &[name, addr] : rt::symbols())
        if (ok) ok = jit->defineHost(name, addr, err);
    if (ok) ok = jit->add(*lm, err);
    void *fp = ok ? jit->lookup("main", err) : nullptr;
    if (!fp) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    auto t1 = std::chrono::steady_clock::now();
    int64_t ret = 0;
    MainCall mc{fp, mainFn->retType->isVoid()};
    if (stackKB) {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, (size_t)stackKB * 1024);
        pthread_t th;
        if (pthread_create(&th, &attr, mainThunk, &mc) != 0) { std::fprintf(stderr, "saqut: thread oluşturulamadı\n"); return 1; }
        pthread_join(th, nullptr);
        pthread_attr_destroy(&attr);
    } else mainThunk(&mc);
    ret = mc.ret;
    auto t2 = std::chrono::steady_clock::now();
    std::fflush(stdout);
    if (timing) {
        auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        std::fprintf(stderr, "[saqut] indir+derle: %.1f ms, çalıştır: %.1f ms\n", ms(t0, t1), ms(t1, t2));
    }
    int64_t live = rt::liveAllocations();
    if (live != 0) {
        std::fprintf(stderr, "SIZINTI: @main bittiğinde %lld canlı ayırma var\n", (long long)live);
        return 3;
    }
    if (rtChecks) {
        auto st = rt::debugStats();
        std::fprintf(stderr, "saqut-desc: created=%lld validated=%lld\n", (long long)st.created, (long long)st.validated);
        if (st.created != st.validated) {
            std::fprintf(stderr, "DESC: %lld nesne oluşturuldu ama %lld tanesinin başlığı ölümde doğrulandı\n",
                         (long long)st.created, (long long)st.validated);
            return 4;
        }
    }
    return (int)ret;
}

} // namespace

int hirRun(const char *path, const backend::JitOptions &opts, bool dumpLIR, bool timing) {
    std::string err;
    std::vector<std::string> errs;
    auto m = load(path, err, &errs);
    if (!m) {
        if (errs.empty()) std::fprintf(stderr, "%s\n", err.c_str());
        for (auto &e : errs) std::fprintf(stderr, "%s\n", e.c_str());
        return 1;
    }
    applyRcOpt(*m, opts);
    return execute(*m, opts, dumpLIR, timing, 0, opts.debugger);
}

// Hazır (doğrulanmış) bir HeavyIR modülünü JIT'le çalıştır (frontend'ler için). args: program argümanları.
hir::RcOptStats applyRcOpt(hir::Module &m, const backend::JitOptions &opts) {
    if (opts.optLevel < 1 || !opts.rcOpt) return {};
    auto st = hir::rcOpt(m);
    if (auto errs = hir::verify(m); !errs.empty())
        std::fprintf(stderr, "saqut: iç hata: rc-opt sonrası HeavyIR doğrulanamadı: %s\n", errs[0].c_str());
    return st;
}

int runModule(const hir::Module &m, const backend::JitOptions &opts, bool dumpLIR, bool timing,
              const std::vector<std::string> &args) {
    rt::setProgramArgs(args);
    return execute(m, opts, dumpLIR, timing, 0, opts.debugger);
}

int hirBuild(const char *path, const backend::JitOptions &opts, const char *outPath) {
    std::string err;
    std::vector<std::string> errs;
    auto m = load(path, err, &errs);
    if (!m) {
        if (errs.empty()) std::fprintf(stderr, "%s\n", err.c_str());
        for (auto &e : errs) std::fprintf(stderr, "%s\n", e.c_str());
        return 1;
    }
    applyRcOpt(*m, opts);
    return buildModule(*m, opts, outPath ? outPath : fs::path(path).stem().string());
}

// AOT: HeavyIR modülü -> object -> runtime ile linklenmiş yürütülebilir dosya
int buildModule(const hir::Module &mod, const backend::JitOptions &opts, const std::string &out) {
    std::string err;
    const hir::Module *m = &mod;
    auto *hmain = m->getFunction("main");
    if (!hmain || hmain->isExtern || !hmain->params.empty() ||
        !(hmain->retType->isVoid() || (hmain->retType->isInt() && hmain->retType->bits == 64))) {
        std::fprintf(stderr, "saqut: @main tanımı yok (beklenen: func i64 @main() veya func void @main())\n");
        return 1;
    }
    auto lm = lowerChecked(*m, err, opts.debugger);
    if (!lm) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }

    // C girişi: int main() { rt_aot_init(); r = saqut_main(); return rt_aot_finish(r); }
    auto &t = lm->types;
    auto *um = lm->getFunction("main");
    um->name = "saqut_main"; // linkage adı; görünen ad "main" kalır
    if (opts.debugger && um->dbgName.empty()) um->dbgName = "main";
    auto *init = lm->addFunction("rt_aot_init", t.voidTy(), {t.i32(), t.ptr()}, lir::Linkage::Extern);
    auto *fin = lm->addFunction("rt_aot_finish", t.i32(), {t.i64()}, lir::Linkage::Extern);
    auto *cm = lm->addFunction("main", t.i32(), {t.i32(), t.ptr()});
    lir::Builder b(*lm);
    b.setInsertPoint(cm->addBlock("entry"));
    b.call(init, {cm->arg(0), cm->arg(1)});
    lir::Value *r = b.i64(0);
    if (um->retType->isVoid()) b.call(um, {});
    else r = b.call(um, {});
    b.ret(b.call(fin, {r}));
    if (auto ve = lir::verify(*lm); !ve.empty()) { std::fprintf(stderr, "saqut: giriş köprüsü: %s\n", ve[0].c_str()); return 1; }

    std::string obj = out + ".o";
    if (!backend::emitObject(*lm, opts, obj, err)) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    // link: c++ -fuse-ld=lld -B<llvm/bin> <obj> libsaqutrt.a -o <out>
    // Derlediğimiz LLVM'in lld'si zorunlu: sistem ld'si (örn. Ubuntu 2.42) .debug_str'yi sondan birleştirip
    // .debug_str_offsets girdilerini başka string'lerin ortasına işaret ettirir (llvm-dwarfdump --verify reddeder).
    std::string lldPath = std::string(SAQUT_LLD_DIR) + "/ld.lld";
    if (!fs::exists(lldPath)) {
        std::fprintf(stderr, "saqut: lld bulunamadı: %s (docs/BUILD.md: LLVM lld ile derlenmeli); sistem ld'sine düşülmez\n",
                     lldPath.c_str());
        if (!std::getenv("SAQUT_KEEP_OBJ")) std::remove(obj.c_str());
        return 1;
    }
    std::string lldDir = std::string("-B") + SAQUT_LLD_DIR;
    pid_t pid = fork();
    if (pid == 0) {
        const char *argv[] = {"c++", "-fuse-ld=lld", lldDir.c_str(), obj.c_str(), SAQUT_RT_LIB, "-o", out.c_str(), nullptr};
        execvp("c++", const_cast<char *const *>(argv));
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    if (!std::getenv("SAQUT_KEEP_OBJ")) std::remove(obj.c_str());
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) { std::fprintf(stderr, "saqut: linkleme başarısız (c++ + lld)\n"); return 1; }
    return 0;
}

int hirFmt(const char *path) {
    std::string err;
    auto m = load(path, err);
    if (!m) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::fputs(hir::print(*m).c_str(), stdout);
    return 0;
}

int hirLower(const char *path) {
    std::string err;
    auto m = load(path, err);
    auto lm = m ? lowerChecked(*m, err) : nullptr;
    if (!lm) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::fputs(lir::print(*lm).c_str(), stdout);
    return 0;
}

// ================================================================ testler

namespace {

struct Directives {
    std::vector<std::string> out;   // ; CIKTI: satır
    std::string panic;              // ; PANIC: alt metin (çıkış 101 beklenir)
    std::vector<std::string> nocall;// ; CAGRISIZ: @fonksiyon  (indirgenmiş LightIR'da rt_panic dışında call yok)
    std::string error;              // ; HATA: alt metin (negatif test)
    bool leakExpected = false;      // ; SIZINTI_BEKLENIR (dedektörün kendi testi: çıkış 3)
    unsigned stackKB = 0;           // ; STACK_KB: N  (@main N KB stack'li thread'de çalışır)
};

Directives directives(const std::string &text) {
    Directives d;
    std::istringstream in(text);
    std::string line;
    auto tag = [&](const char *t, std::string &out) {
        size_t n = std::strlen(t);
        if (line.compare(0, n, t) == 0) { out = line.substr(n); return true; }
        return false;
    };
    while (std::getline(in, line)) {
        std::string v;
        if (tag("; CIKTI: ", v)) d.out.push_back(v);
        else if (line == "; CIKTI:") d.out.push_back("");
        else if (tag("; PANIC: ", v)) d.panic = v;
        else if (tag("; CAGRISIZ: @", v)) d.nocall.push_back(v);
        else if (tag("; HATA: ", v)) d.error = v;
        else if (line == "; SIZINTI_BEKLENIR") d.leakExpected = true;
        else if (tag("; STACK_KB: ", v)) d.stackKB = (unsigned)std::stoul(v);
    }
    return d;
}

std::vector<fs::path> listDir(const fs::path &dir, const char *ext) {
    std::vector<fs::path> v;
    if (fs::exists(dir))
        for (auto &e : fs::directory_iterator(dir))
            if (e.path().extension() == ext) v.push_back(e.path());
    std::sort(v.begin(), v.end());
    return v;
}

// Modülü ayrı bir süreçte çalıştır (panic süreci sonlandırır, sızıntı sayacı test başına temiz)
struct RunResult {
    int code;
    std::string out, err;
};
RunResult runIsolated(const hir::Module &m, const backend::JitOptions &opts, unsigned stackKB) {
    std::FILE *fo = std::tmpfile(), *fe = std::tmpfile();
    std::fflush(stdout);
    std::fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fileno(fo), 1);
        dup2(fileno(fe), 2);
        int c = execute(m, opts, false, false, stackKB, true); // testlerde desc denetimi her zaman açık
        std::fflush(stdout);
        std::fflush(stderr);
        _exit(c);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    auto slurp = [](std::FILE *f) {
        std::string s;
        std::fseek(f, 0, SEEK_SET);
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
        std::fclose(f);
        return s;
    };
    RunResult r;
    r.code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    r.out = slurp(fo);
    r.err = slurp(fe);
    return r;
}

std::vector<std::string> lines(const std::string &s) {
    std::vector<std::string> v;
    std::istringstream in(s);
    std::string l;
    while (std::getline(in, l)) v.push_back(l);
    return v;
}

} // namespace

int hirTests(const backend::JitOptions &opts) {
    int fails = 0, count = 0, neg = 0, runs = 0;
    long long descObjs = 0;
    unsigned rcPairs = 0;
    auto check = [&](bool ok, const std::string &what, const std::string &detail) {
        ++count;
        if (!ok) {
            ++fails;
            std::printf("  [FAIL] %s\n         %s\n", what.c_str(), detail.c_str());
        }
    };
    fs::path root(SAQUT_SOURCE_DIR);

    for (auto &path : listDir(root / "tests" / "hir", ".hir")) {
        std::string name = path.filename().string(), text, err;
        readFile(path.string(), text);
        auto d = directives(text);
        auto m = load(path.string(), err);
        if (!m) { check(false, name, err); continue; }

        // tur testi: print -> parse -> print
        std::string t1 = hir::print(*m), perr;
        hir::ParseOptions po;
        po.moduleName = m->name;
        auto m2 = hir::parse(t1, po, perr);
        check(m2 && hir::print(*m2) == t1, name + " tur testi", perr.empty() ? "metin farklı" : perr);

        // indirgeme ve CAGRISIZ (field_get/array erişimi çağrı üretmemeli)
        auto lm = lowerChecked(*m, err);
        if (!lm) { check(false, name + " indirgeme", err); continue; }
        { // debug açık indirgeme: LightIR doğrulanmalı ve debug modeliyle birlikte tur testinden geçmeli
            std::string derr;
            auto dm = lowerChecked(*m, derr, true);
            std::string d1 = dm ? lir::print(*dm) : "", lerr;
            lir::ParseOptions lpo;
            lpo.moduleName = m->name;
            auto dm2 = dm ? lir::parse(d1, lpo, lerr) : nullptr;
            check(dm && dm2 && lir::print(*dm2) == d1, name + " debug'lı LightIR (doğrulama + tur testi)",
                  !derr.empty() ? derr : lerr.empty() ? "metin farklı" : lerr);
        }
        { // indirgenmiş LightIR de metin olarak tur testinden geçmeli
            std::string l1 = lir::print(*lm), lerr;
            lir::ParseOptions lpo;
            lpo.moduleName = lm->name;
            auto lm2 = lir::parse(l1, lpo, lerr);
            check(lm2 && lir::print(*lm2) == l1, name + " indirgenmiş LightIR tur testi", lerr.empty() ? "metin farklı" : lerr);
        }
        for (auto &fn : d.nocall) {
            auto *lf = lm->getFunction(fn);
            int calls = 0;
            std::string which;
            if (lf)
                for (auto &bb : lf->blocks)
                    for (auto &I : bb->insts)
                        if ((I->op == lir::Opcode::Call && I->callee->name != "rt_panic") || I->op == lir::Opcode::CallIndirect) {
                            ++calls;
                            which += " @" + (I->callee ? I->callee->name : std::string("?"));
                        }
            check(lf && calls == 0, name + ": @" + fn + " indirgenmiş LightIR'da çağrısız",
                  lf ? std::to_string(calls) + " çağrı bulundu:" + which : "fonksiyon yok");
        }

        // çalıştır
        ++runs;
        auto r = runIsolated(*m, opts, d.stackKB);

        // rc-opt eşdeğerliği: aynı program rc-opt açık (-O3) ve kapalı çalıştırıldığında çıktı, çıkış kodu (3 = sızıntı) ve
        // (panic'te) stderr birebir aynı olmalı. `r` (yukarıdaki koşu) rc-opt'suz.
        {
            std::string rerr;
            auto mo = load(path.string(), rerr);
            auto st = mo ? applyRcOpt(*mo, opts) : hir::RcOptStats{};
            auto vo = mo ? hir::verify(*mo) : std::vector<std::string>{};
            check(mo && vo.empty(), name + " rc-opt sonrası HeavyIR doğrulaması", vo.empty() ? rerr : vo[0]);
            if (mo) {
                auto ro = runIsolated(*mo, opts, d.stackKB);
                bool same = ro.code == r.code && ro.out == r.out && (d.panic.empty() || ro.err == r.err);
                check(same, name + " rc-opt açık/kapalı eşdeğer (" + std::to_string(st.pairs()) + " çift silindi)",
                      "çıkış " + std::to_string(r.code) + " -> " + std::to_string(ro.code) + (ro.out != r.out ? ", stdout farklı" : "") +
                          (ro.err != r.err && !d.panic.empty() ? ", stderr farklı" : ""));
                rcPairs += st.pairs();
            }
        }

        // KRİTİK: tüm debug etiketleri silinince davranış birebir aynı kalmalı
        {
            hir::ParseOptions spo;
            spo.moduleName = m->name;
            std::string serr;
            auto ms = hir::parse(t1, spo, serr);
            if (!ms) { check(false, name + " etiketsiz kopya", serr); }
            else {
                bool hadTags = t1.find("\ndebug ") != std::string::npos;
                hir::stripDebug(*ms);
                std::string st = hir::print(*ms);
                std::string lerr;
                auto lms = lowerChecked(*ms, lerr);
                check(st.find("\ndebug ") == std::string::npos && (!hadTags || st != t1),
                      name + " etiketler silindi", "printer etiket yazmaya devam ediyor");
                check(lms && lir::print(*lms) == lir::print(*lm), name + " etiketsiz: indirgenmiş LightIR aynı",
                      lerr.empty() ? "LightIR metni farklı" : lerr);
                auto rs = runIsolated(*ms, opts, d.stackKB);
                check(rs.code == r.code && rs.out == r.out, name + " etiketsiz: çıktı ve çıkış kodu aynı",
                      "çıkış " + std::to_string(r.code) + " -> " + std::to_string(rs.code));
            }
        }
        if (d.leakExpected) {
            check(r.code == 3 && r.err.find("SIZINTI: @main bittiğinde 1 canlı ayırma") != std::string::npos,
                  name + " (sızıntı yakalanmalı)", "çıkış " + std::to_string(r.code) + ", stderr: " + r.err);
        } else if (!d.panic.empty()) {
            check(r.code == 101 && r.err.find(d.panic) != std::string::npos, name + " (panic beklenir)",
                  "çıkış " + std::to_string(r.code) + ", stderr: " + r.err);
        } else {
            auto got = lines(r.out);
            check(r.code == 0, name + " (çıkış 0, sızıntı yok, desc doğrulandı)", "çıkış " + std::to_string(r.code) + ", stderr: " + r.err);
            long long created = -1, validated = -2;
            if (auto p = r.err.find("saqut-desc: "); p != std::string::npos)
                std::sscanf(r.err.c_str() + p, "saqut-desc: created=%lld validated=%lld", &created, &validated);
            check(created == validated, name + " desc denetimi", r.err);
            if (created > 0) descObjs += created;
            std::string diff;
            for (size_t k = 0; k < std::max(got.size(), d.out.size()); ++k) {
                std::string g = k < got.size() ? got[k] : "<yok>", w = k < d.out.size() ? d.out[k] : "<yok>";
                if (g != w) { diff = "satır " + std::to_string(k + 1) + ": beklenen '" + w + "', alınan '" + g + "'"; break; }
            }
            check(diff.empty(), name + " çıktısı", diff);
        }
    }

    // ---- tip tanımlayıcısı içeriği: üretilen desc'ler runtime'ın beklediği yerleşimde mi?
    {
        std::string text = R"(
obj Node { val: i64, next: opt<Node> }
obj Item { key: i64, id: u32 }
struct Pair { name: string, score: f64 }
obj Holder { p: Pair, items: array<Item> }
func i64 @main() {
  ret i64 0
}
func void @use(Node %n, Item %i, Holder %h) {
  %a = array_new Item 1
  release array<Item> %a
  ret void
}
)";
        hir::ParseOptions po;
        std::string perr, jerr;
        auto m = hir::parse(text, po, perr);
        auto lm = m ? lowerChecked(*m, perr) : nullptr;
        auto jit = lm ? backend::Jit::create(opts, jerr) : nullptr;
        bool ok = jit != nullptr;
        for (auto &[n, a] : rt::symbols())
            if (ok) ok = jit->defineHost(n, a, jerr);
        if (ok) ok = jit->add(*lm, jerr);
        auto get = [&](const char *n) { return ok ? static_cast<const rt::TypeDesc *>(jit->lookup(n, jerr)) : nullptr; };
        auto *node = get("desc.Node"), *item = get("desc.Item"), *pair = get("desc.Pair"), *holder = get("desc.Holder"),
             *arr = get("desc.array.Item_");
        std::string why;
        auto need = [&](bool c, const char *w) { if (!c && why.empty()) why = w; };
        need(node && item && pair && holder && arr, "desc sembolleri bulunamadı");
        if (why.empty()) {
            need(node->version == rt::TYPEDESC_VERSION && node->kind == rt::KIND_OBJ && std::string(node->name) == "Node", "Node başlığı");
            need(node->size == 32 && node->fieldCount == 2, "Node boyut/alan sayısı");
            need(std::string(node->fields[0].name) == "val" && node->fields[0].offset == 16 && node->fields[0].code == rt::CODE_I64 &&
                     node->fields[0].flags == 0 && node->fields[0].type == nullptr, "Node.val");
            need(std::string(node->fields[1].name) == "next" && node->fields[1].offset == 24 && node->fields[1].code == rt::CODE_OPT &&
                     node->fields[1].flags == (rt::FIELD_OWNED_REF | rt::FIELD_NULLABLE) && node->fields[1].type == node,
                 "Node.next (kendine referans)");
            need(node->drop != nullptr, "Node drop (referans alanı var)");
            need(item->drop == nullptr && item->fields[1].code == rt::CODE_U32 && item->size == 32, "Item (referanssız: drop null)");
            need(pair->kind == rt::KIND_STRUCT && pair->size == 16 && pair->fields[0].code == rt::CODE_REF &&
                     std::string(pair->fields[0].type->name) == "string" && pair->fields[0].type->kind == rt::KIND_STRING &&
                     pair->fields[1].code == rt::CODE_F64 && pair->fields[1].offset == 8, "Pair (değer struct)");
            need(holder->fields[0].code == rt::CODE_STRUCT && holder->fields[0].type == pair &&
                     holder->fields[0].flags == rt::FIELD_HAS_REFS && holder->fields[1].type == arr && holder->drop, "Holder");
            need(arr->kind == rt::KIND_ARRAY && arr->elem == item && arr->elemCode == rt::CODE_REF && arr->elemSize == 8 &&
                     arr->size == 40 && arr->drop != nullptr && std::string(arr->name) == "array<Item>", "array<Item>");
        }
        check(why.empty(), "tip tanımlayıcısı içeriği", why + " " + perr + jerr);
    }

    // ---- desc dedektörünün kendisi: bozuk başlık yakalanmalı (çıkış 102)
    {
        std::fflush(stdout);
        pid_t pid = fork();
        if (pid == 0) {
            int devnull = open("/dev/null", O_WRONLY);
            dup2(devnull, 2);
            rt::setDebugChecks(true);
            static const rt::TypeDesc bad = {99, rt::KIND_OBJ, "bozuk", 16, nullptr, nullptr, 0, 0, nullptr, 0};
            void *(*rtNew)(const rt::TypeDesc *, int64_t) = nullptr;
            for (auto &[n, a] : rt::symbols())
                if (!std::strcmp(n, "rt_new")) rtNew = reinterpret_cast<void *(*)(const rt::TypeDesc *, int64_t)>(a);
            rtNew(&bad, 16);
            _exit(0);
        }
        int st = 0;
        waitpid(pid, &st, 0);
        check(WIFEXITED(st) && WEXITSTATUS(st) == 102, "desc dedektörü bozuk sürümü yakalar",
              "çıkış " + std::to_string(WIFEXITED(st) ? WEXITSTATUS(st) : -1));
    }

    // ---- değişmezlik: her HeavyIR komutunun docs/heavyir-ownership.md tablosunda satırı olmalı
    {
        std::string doc;
        bool have = readFile((root / "docs" / "heavyir-ownership.md").string(), doc);
        std::string missing;
        for (unsigned k = 0; k < hir::OP_COUNT; ++k) {
            std::string row = std::string("| `") + hir::opName((hir::Op)k) + "` |";
            bool found = have && (doc.compare(0, row.size() - 1, row.substr(0, row.size() - 1)) == 0 ||
                                  doc.find("\n" + row) != std::string::npos);
            if (!found) missing += std::string(" ") + hir::opName((hir::Op)k);
        }
        check(have && missing.empty(), "sahiplik tablosu her komutu kapsar (docs/heavyir-ownership.md)",
              have ? "tabloda satırı olmayan komutlar:" + missing : "docs/heavyir-ownership.md okunamadı");
    }

    // ---- rc-opt birim testleri: tests/rcopt/*.hir (silinen çift sayıları + kalan retain/release sayıları)
    for (auto &path : listDir(root / "tests" / "rcopt", ".hir")) {
        std::string name = path.filename().string(), text, err;
        readFile(path.string(), text);
        auto m = load(path.string(), err);
        if (!m) { check(false, "rcopt: " + name, err); continue; }
        auto field = [&](const char *tag, const char *dflt) {
            std::string k = std::string("; ") + tag + ": ";
            auto p = text.find(k);
            if (p == std::string::npos) return std::string(dflt);
            auto e = text.find('\n', p);
            return text.substr(p + k.size(), e - p - k.size());
        };
        backend::JitOptions o3 = opts;
        o3.optLevel = 3;
        o3.rcOpt = true;
        auto st = applyRcOpt(*m, o3);
        std::string out = hir::print(*m);
        int ret = 0, rel = 0;
        std::istringstream in(out);
        for (std::string l; std::getline(in, l);) {
            auto b = l.find_first_not_of(' ');
            if (b == std::string::npos) continue;
            if (l.compare(b, 7, "retain ") == 0) ++ret;
            if (l.compare(b, 8, "release ") == 0) ++rel;
        }
        char want[64];
        std::snprintf(want, sizeof want, "retain=%d release=%d", ret, rel);
        std::string detail = "silinen A=" + std::to_string(st.adjacent) + " B=" + std::to_string(st.interval) + ", kalan " + want;
        check(std::to_string(st.adjacent) == field("KURAL_A", "?") && std::to_string(st.interval) == field("KURAL_B", "?") &&
                  field("KALAN", "?") == want,
              "rcopt: " + name, detail + "; beklenen A=" + field("KURAL_A", "?") + " B=" + field("KURAL_B", "?") + " kalan " + field("KALAN", "?"));
        // -O0 ve --no-rc-opt: geçiş hiç çalışmaz
        for (int mode = 0; mode < 2; ++mode) {
            std::string e2;
            auto m0 = load(path.string(), e2);
            backend::JitOptions o = opts;
            if (mode == 0) o.optLevel = 0;
            else o.rcOpt = false;
            auto s0 = applyRcOpt(*m0, o);
            check(s0.pairs() == 0 && hir::print(*m0) == hir::print(*load(path.string(), e2)),
                  "rcopt: " + name + (mode == 0 ? " -O0'da çalışmaz" : " --no-rc-opt ile çalışmaz"), "geçiş yine de çalıştı");
        }
    }

    for (auto &path : listDir(root / "tests" / "neg-hir", ".hir")) {
        std::string name = path.filename().string(), text, err;
        readFile(path.string(), text);
        auto d = directives(text);
        auto m = load(path.string(), err);
        ++neg;
        check(!m && !d.error.empty() && err.find(d.error) != std::string::npos, "negatif: " + name,
              "beklenen: '" + d.error + "'  alınan: '" + (m ? std::string("(hata yok)") : err) + "'");
    }
    std::printf("hir testleri: %d/%d geçti (%d program çalıştırıldı, %d negatif; %lld heap nesnesinin desc başlığı doğum+ölümde doğrulandı; "
                "rc-opt eşdeğerliğinde %u çift silindi)\n",
                count - fails, count, runs, neg, descObjs, rcPairs);
    return fails;
}

} // namespace saqut::driver
