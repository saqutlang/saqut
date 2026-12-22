#include "driver/HirDriver.h"
#include "heavyir/RuntimeDeclarations.h"
#include "runtime/RuntimeFunctions.h"

#include "heavyir/CycleAnalysis.h"
#include "heavyir/Lower.h"
#include "heavyir/Parser.h"
#include "lightir/Builder.h"
#include "lightir/IR.h"
#include "lightir/Parser.h"
#include "runtime/isolate.h"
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

// Parse + verify. On error writes the first one to `err` ("file:line:column: message").
std::unique_ptr<hir::Module> load(const std::string &path, std::string &err, std::vector<std::string> *allErrs = nullptr) {
    std::string text;
    if (!readFile(path, text)) { err = path + ": could not be read"; return nullptr; }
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

// Lower + verify the LightIR (a lowering error = a compiler bug)
std::unique_ptr<lir::Module> lowerChecked(const hir::Module &m, std::string &err, bool debug = false) {
    hir::LowerOptions lo;
    lo.debug = debug;
    auto lm = hir::lower(m, lo);
    auto errs = lir::verify(*lm);
    if (!errs.empty()) {
        err = "lowering error (LightIR failed verification): " + errs[0];
        return nullptr;
    }
    return lm;
}

// JIT the module, call @main, check for leaks. Returns the exit code.
// Run @main on a separate thread with the given stack size (goroutine simulation)
struct MainCall {
    void *fp;
    bool isVoid;
    bool debugReport;
    void (*beforeMain)() = nullptr;
    int64_t ret = 0;
};
// Runs on the isolate's own aligned stack (B1): main, then the program-end collection.
void mainThunk(void *p) {
    auto *c = static_cast<MainCall *>(p);
    if (c->beforeMain) c->beforeMain();
    if (c->isVoid) reinterpret_cast<void (*)()>(c->fp)();
    else c->ret = reinterpret_cast<int64_t (*)()>(c->fp)();
    rt::finishProgram(c->debugReport);
}

// rtChecks: runtime debug checking (every heap object's desc version/kind is validated at birth and death)
int execute(const hir::Module &m, const backend::JitOptions &opts, bool dumpLIR, bool timing, unsigned stackKB = 0,
            bool rtChecks = false, void (*beforeMain)() = nullptr) {
    rt::setDebugChecks(rtChecks);
    auto t0 = std::chrono::steady_clock::now();
    std::string err;
    auto lm = lowerChecked(m, err, opts.debugger);
    if (!lm) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    if (dumpLIR) std::fputs(lir::print(*lm).c_str(), stdout);
    if (opts.dumpCycles) std::fputs(hir::CycleAnalysis(m).dump().c_str(), stderr);
    auto *mainFn = m.getFunction("main");
    if (!mainFn || mainFn->isExtern || !mainFn->params.empty() ||
        !(mainFn->retType->isVoid() || (mainFn->retType->isInt() && mainFn->retType->bits == 64))) {
        std::fprintf(stderr, "saqut: no @main definition (expected: func i64 @main() or func void @main())\n");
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
    MainCall mc{fp, mainFn->retType->isVoid(), rtChecks, beforeMain};
    rt::Isolate *isolate = rt::isolateCreate();
    rt::runOnNewStack(isolate, (size_t)stackKB * 1024, mainThunk, &mc);
    ret = mc.ret;
    auto t2 = std::chrono::steady_clock::now();
    std::fflush(stdout);
    if (timing) {
        auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        std::fprintf(stderr, "[saqut] lower+compile: %.1f ms, run: %.1f ms\n", ms(t0, t1), ms(t1, t2));
    }
    int64_t live = rt::liveAllocations();
    rt::isolateDestroy(isolate);
    if (live != 0 && (rt::strictLeaks() || !rt::anyThreadPanicked())) {
        std::fprintf(stderr, "LEAK: %lld live allocations when @main finished\n", (long long)live);
        return 3;
    }
    if (rtChecks) {
        auto st = rt::debugStats();
        std::fprintf(stderr, "saqut-desc: created=%lld validated=%lld\n", (long long)st.created, (long long)st.validated);
        if (st.created != st.validated && !rt::anyThreadPanicked()) {
            std::fprintf(stderr, "DESC: %lld objects were created but only %lld had their header validated at death\n",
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

// JIT-run a ready (verified) HeavyIR module (for frontends). args: program arguments.
hir::RcOptStats applyRcOpt(hir::Module &m, const backend::JitOptions &opts) {
    if (opts.optLevel < 1 || !opts.rcOpt) return {};
    auto st = hir::rcOpt(m);
    if (auto errs = hir::verify(m); !errs.empty()) {
        // a broken module must not be compiled, let alone run
        std::fflush(stdout);
        std::fprintf(stderr,
                     "saqut: internal error: HeavyIR failed verification after rc-opt: %s\n",
                     errs[0].c_str());
        std::exit(1);
    }
    return st;
}

int runModuleForDebugger(const hir::Module &m, const backend::JitOptions &opts,
                         const std::vector<std::string> &args, void (*beforeMain)()) {
    rt::setProgramArgs(args);
    return execute(m, opts, false, false, 0, false, beforeMain);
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

// AOT: HeavyIR module -> object -> executable linked with the runtime
int buildModule(const hir::Module &mod, const backend::JitOptions &opts, const std::string &out) {
    std::string err;
    const hir::Module *m = &mod;
    auto *hmain = m->getFunction("main");
    if (!hmain || hmain->isExtern || !hmain->params.empty() ||
        !(hmain->retType->isVoid() || (hmain->retType->isInt() && hmain->retType->bits == 64))) {
        std::fprintf(stderr, "saqut: no @main definition (expected: func i64 @main() or func void @main())\n");
        return 1;
    }
    auto lm = lowerChecked(*m, err, opts.debugger);
    if (!lm) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }

    // C entry point: int main() { rt_aot_init(); r = saqut_main(); return rt_aot_finish(r); }
    auto &t = lm->types;
    auto *um = lm->getFunction("main");
    um->name = "saqut_main"; // linkage name; the visible name stays "main"
    if (opts.debugger && um->dbgName.empty()) um->dbgName = "main";
    auto *init = hir::declareRuntimeFunction(*lm, hir::RuntimeId::rt_aot_init);
    auto *fin = hir::declareRuntimeFunction(*lm, hir::RuntimeId::rt_aot_finish);
    auto *run = hir::declareRuntimeFunction(*lm, hir::RuntimeId::rt_aot_run);
    lir::Builder b(*lm);
    // saqut_entry(): the program on the runtime's own stack (rt_aot_run switches to it)
    auto *entry = lm->addFunction("saqut_entry", t.i64(), {});
    b.setInsertPoint(entry->addBlock("entry"));
    lir::Value *r = b.i64(0);
    if (um->retType->isVoid()) b.call(um, {});
    else r = b.call(um, {});
    b.ret(r);
    auto *cm = lm->addFunction("main", t.i32(), {t.i32(), t.ptr()});
    b.setInsertPoint(cm->addBlock("entry"));
    b.call(init, {cm->arg(0), cm->arg(1)});
    b.ret(b.call(fin, {b.call(run, {})}));
    if (auto ve = lir::verify(*lm); !ve.empty()) { std::fprintf(stderr, "saqut: entry bridge: %s\n", ve[0].c_str()); return 1; }

    std::string obj = out + ".o";
    if (!backend::emitObject(*lm, opts, obj, err)) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    // link: c++ -fuse-ld=lld -B<llvm/bin> <obj> libsaqutrt.a -o <out>
    // The lld of the LLVM we build is mandatory: the system ld (e.g. Ubuntu 2.42) merges .debug_str from the end
    // and makes .debug_str_offsets entries point into the middle of other strings (llvm-dwarfdump --verify rejects it).
    std::string lldPath = std::string(SAQUT_LLD_DIR) + "/ld.lld";
    if (!fs::exists(lldPath)) {
        std::fprintf(stderr, "saqut: lld not found: %s (docs/BUILD.md: must be built with LLVM lld); no fallback to the system ld\n",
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
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) { std::fprintf(stderr, "saqut: linking failed (c++ + lld)\n"); return 1; }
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

// ================================================================ tests

namespace {

struct Directives {
    std::vector<std::string> out;   // ; OUTPUT: line
    std::string panic;              // ; PANIC: substring (exit 101 expected)
    std::vector<std::string> nocall;// ; NO_CALLS: @function  (no call other than rt_panic in the lowered LightIR)
    std::string error;              // ; ERROR: substring (negative test)
    bool leakExpected = false;      // ; LEAK_EXPECTED (the detector's own test: exit 3)
    unsigned stackKB = 0;           // ; STACK_KB: N  (@main runs on a thread with an N KB stack)
    bool debug = false;             // ; DEBUG: on  (run as with --debug: overflow checks, K-80)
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
        if (tag("; OUTPUT: ", v)) d.out.push_back(v);
        else if (line == "; OUTPUT:") d.out.push_back("");
        else if (tag("; PANIC: ", v)) d.panic = v;
        else if (tag("; NO_CALLS: @", v)) d.nocall.push_back(v);
        else if (tag("; ERROR: ", v)) d.error = v;
        else if (line == "; LEAK_EXPECTED") d.leakExpected = true;
        else if (tag("; STACK_KB: ", v)) d.stackKB = (unsigned)std::stoul(v);
        else if (line == "; DEBUG: on") d.debug = true;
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

// Run the module in a separate process (a panic ends the process; the leak counter is clean per test)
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
        int c = execute(m, opts, false, false, stackKB, true); // desc checking is always on in tests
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
        check(m2 && hir::print(*m2) == t1, name + " round trip", perr.empty() ? "text differs" : perr);

        // lowering and NO_CALLS (field_get/array access must not produce calls)
        auto lm = lowerChecked(*m, err);
        if (!lm) { check(false, name + " lowering", err); continue; }
        { // lowering with debug on: the LightIR must verify and round-trip together with its debug model
            std::string derr;
            auto dm = lowerChecked(*m, derr, true);
            std::string d1 = dm ? lir::print(*dm) : "", lerr;
            lir::ParseOptions lpo;
            lpo.moduleName = m->name;
            auto dm2 = dm ? lir::parse(d1, lpo, lerr) : nullptr;
            check(dm && dm2 && lir::print(*dm2) == d1, name + " LightIR with debug (verification + round trip)",
                  !derr.empty() ? derr : lerr.empty() ? "text differs" : lerr);
        }
        { // the lowered LightIR must also round-trip as text
            std::string l1 = lir::print(*lm), lerr;
            lir::ParseOptions lpo;
            lpo.moduleName = lm->name;
            auto lm2 = lir::parse(l1, lpo, lerr);
            check(lm2 && lir::print(*lm2) == l1, name + " lowered LightIR round trip", lerr.empty() ? "text differs" : lerr);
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
            check(lf && calls == 0, name + ": @" + fn + " has no calls in the lowered LightIR",
                  lf ? std::to_string(calls) + " calls found:" + which : "no such function");
        }

        // run
        ++runs;
        backend::JitOptions run = opts;
        run.debugger = opts.debugger || d.debug;
        auto r = runIsolated(*m, run, d.stackKB);

        // rc-opt equivalence: when the same program runs with rc-opt on (-O3) and off, the output, exit code (3 = leak) and
        // (on panic) stderr must be identical. `r` (the run above) is without rc-opt.
        {
            std::string rerr;
            auto mo = load(path.string(), rerr);
            auto st = mo ? applyRcOpt(*mo, opts) : hir::RcOptStats{};
            auto vo = mo ? hir::verify(*mo) : std::vector<std::string>{};
            check(mo && vo.empty(), name + " HeavyIR verification after rc-opt", vo.empty() ? rerr : vo[0]);
            if (mo) {
                auto ro = runIsolated(*mo, run, d.stackKB);
                bool same = ro.code == r.code && ro.out == r.out && (d.panic.empty() || ro.err == r.err);
                check(same, name + " rc-opt on/off equivalent (" + std::to_string(st.pairs()) + " pairs removed)",
                      "exit " + std::to_string(r.code) + " -> " + std::to_string(ro.code) + (ro.out != r.out ? ", stdout differs" : "") +
                          (ro.err != r.err && !d.panic.empty() ? ", stderr differs" : ""));
                rcPairs += st.pairs();
            }
        }

        // CRITICAL: behavior must stay identical when all debug tags are removed
        {
            hir::ParseOptions spo;
            spo.moduleName = m->name;
            std::string serr;
            auto ms = hir::parse(t1, spo, serr);
            if (!ms) { check(false, name + " copy without tags", serr); }
            else {
                bool hadTags = t1.find("\ndebug ") != std::string::npos;
                hir::stripDebug(*ms);
                std::string st = hir::print(*ms);
                std::string lerr;
                auto lms = lowerChecked(*ms, lerr);
                check(st.find("\ndebug ") == std::string::npos && (!hadTags || st != t1),
                      name + " tags removed", "the printer still writes tags");
                check(lms && lir::print(*lms) == lir::print(*lm), name + " without tags: lowered LightIR is the same",
                      lerr.empty() ? "LightIR text differs" : lerr);
                auto rs = runIsolated(*ms, run, d.stackKB);
                check(rs.code == r.code && rs.out == r.out, name + " without tags: output and exit code are the same",
                      "exit " + std::to_string(r.code) + " -> " + std::to_string(rs.code));
            }
        }
        if (d.leakExpected) {
            check(r.code == 3 && r.err.find("LEAK: 1 live allocations when @main finished") != std::string::npos,
                  name + " (the leak must be caught)", "exit " + std::to_string(r.code) + ", stderr: " + r.err);
        } else if (!d.panic.empty()) {
            check(r.code == 101 && r.err.find(d.panic) != std::string::npos, name + " (a panic is expected)",
                  "exit " + std::to_string(r.code) + ", stderr: " + r.err);
        } else {
            auto got = lines(r.out);
            check(r.code == 0, name + " (exit 0, no leak, desc validated)", "exit " + std::to_string(r.code) + ", stderr: " + r.err);
            long long created = -1, validated = -2;
            if (auto p = r.err.find("saqut-desc: "); p != std::string::npos)
                std::sscanf(r.err.c_str() + p, "saqut-desc: created=%lld validated=%lld", &created, &validated);
            check(created == validated, name + " desc check", r.err);
            if (created > 0) descObjs += created;
            std::string diff;
            for (size_t k = 0; k < std::max(got.size(), d.out.size()); ++k) {
                std::string g = k < got.size() ? got[k] : "<yok>", w = k < d.out.size() ? d.out[k] : "<yok>";
                if (g != w) { diff = "line " + std::to_string(k + 1) + ": expected '" + w + "', got '" + g + "'"; break; }
            }
            check(diff.empty(), name + " output", diff);
        }
    }

    // ---- type descriptor contents: do the generated descs have the layout the runtime expects?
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
        need(node && item && pair && holder && arr, "desc symbols not found");
        if (why.empty()) {
            need(node->version == rt::TYPEDESC_VERSION && node->kind == rt::KIND_OBJ && std::string(node->name) == "Node", "Node header");
            need(node->size == 32 && node->fieldCount == 2, "Node size/field count");
            need(std::string(node->fields[0].name) == "val" && node->fields[0].offset == 16 && node->fields[0].code == rt::CODE_I64 &&
                     node->fields[0].flags == 0 && node->fields[0].type == nullptr, "Node.val");
            need(std::string(node->fields[1].name) == "next" && node->fields[1].offset == 24 && node->fields[1].code == rt::CODE_OPT &&
                     node->fields[1].flags == (rt::FIELD_OWNED_REF | rt::FIELD_NULLABLE) && node->fields[1].type == node,
                 "Node.next (self reference)");
            need(node->drop != nullptr, "Node drop (has a reference field)");
            need(item->drop == nullptr && item->fields[1].code == rt::CODE_U32 && item->size == 32, "Item (no references: drop is null)");
            need(pair->kind == rt::KIND_STRUCT && pair->size == 16 && pair->fields[0].code == rt::CODE_REF &&
                     std::string(pair->fields[0].type->name) == "string" && pair->fields[0].type->kind == rt::KIND_STRING &&
                     pair->fields[1].code == rt::CODE_F64 && pair->fields[1].offset == 8, "Pair (value struct)");
            need(holder->fields[0].code == rt::CODE_STRUCT && holder->fields[0].type == pair &&
                     holder->fields[0].flags == rt::FIELD_HAS_REFS && holder->fields[1].type == arr && holder->drop, "Holder");
            need(arr->kind == rt::KIND_ARRAY && arr->elem == item && arr->elemCode == rt::CODE_REF && arr->elemSize == 8 &&
                     arr->size == 40 && arr->drop != nullptr && std::string(arr->name) == "array<Item>", "array<Item>");
        }
        check(why.empty(), "type descriptor contents", why + " " + perr + jerr);
    }

    // ---- the desc detector itself: a corrupt header must be caught (exit 102)
    {
        std::fflush(stdout);
        pid_t pid = fork();
        if (pid == 0) {
            int devnull = open("/dev/null", O_WRONLY);
            dup2(devnull, 2);
            rt::setDebugChecks(true);
            static const rt::TypeDesc bad = {99, rt::KIND_OBJ, "corrupt", 16, nullptr, nullptr, 0, 0, nullptr, 0};
            decltype(&rt::rt_new) rtNew = nullptr;
            for (auto &[n, a] : rt::symbols())
                if (!std::strcmp(n, "rt_new"))
                    rtNew = reinterpret_cast<decltype(&rt::rt_new)>(a);
            rtNew(&bad, 16);
            _exit(0);
        }
        int st = 0;
        waitpid(pid, &st, 0);
        check(WIFEXITED(st) && WEXITSTATUS(st) == 102, "desc detector catches a corrupt version",
              "exit " + std::to_string(WIFEXITED(st) ? WEXITSTATUS(st) : -1));
    }

    // ---- a module that fails verification after rc-opt must stop the process before it can run
    {
        std::fflush(stdout);
        pid_t pid = fork();
        if (pid == 0) {
            int devnull = open("/dev/null", O_WRONLY);
            dup2(devnull, 2);
            std::string parseError;
            auto broken = hir::parse(
                "func void @main() {\n  call_runtime void @rt_not_registered()\n  ret void\n}\n",
                {}, parseError);
            if (!broken)
                _exit(2);
            backend::JitOptions optimizing;
            optimizing.optLevel = 2;
            applyRcOpt(*broken, optimizing);
            _exit(0); // applyRcOpt returned: the broken module would run
        }
        int st = 0;
        waitpid(pid, &st, 0);
        check(WIFEXITED(st) && WEXITSTATUS(st) == 1, "a failed verification after rc-opt stops",
              "exit " + std::to_string(WIFEXITED(st) ? WEXITSTATUS(st) : -1));
    }

    // ---- invariant: every HeavyIR instruction must have a row in the docs/heavyir-ownership.md table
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
        check(have && missing.empty(), "the ownership table covers every instruction (docs/heavyir-ownership.md)",
              have ? "instructions with no row in the table:" + missing : "docs/heavyir-ownership.md could not be read");
    }

    // ---- rc-opt unit tests: tests/rcopt/*.hir (removed pair counts + remaining retain/release counts)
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
        std::string detail = "removed A=" + std::to_string(st.adjacent) + " B=" + std::to_string(st.interval) + " C=" +
                             std::to_string(st.moved) + ", remaining " + want;
        check(std::to_string(st.adjacent) == field("RULE_A", "?") && std::to_string(st.interval) == field("RULE_B", "?") &&
                  std::to_string(st.moved) == field("RULE_C", "0") && field("REMAINING", "?") == want,
              "rcopt: " + name,
              detail + "; expected A=" + field("RULE_A", "?") + " B=" + field("RULE_B", "?") + " C=" + field("RULE_C", "0") +
                  " remaining " + field("REMAINING", "?"));
        // -O0 and --no-rc-opt: the pass never runs
        for (int mode = 0; mode < 2; ++mode) {
            std::string e2;
            auto m0 = load(path.string(), e2);
            backend::JitOptions o = opts;
            if (mode == 0) o.optLevel = 0;
            else o.rcOpt = false;
            auto s0 = applyRcOpt(*m0, o);
            check(s0.pairs() == 0 && hir::print(*m0) == hir::print(*load(path.string(), e2)),
                  "rcopt: " + name + (mode == 0 ? " does not run at -O0" : " does not run with --no-rc-opt"), "the pass ran anyway");
        }
    }

    for (auto &path : listDir(root / "tests" / "neg-hir", ".hir")) {
        std::string name = path.filename().string(), text, err;
        readFile(path.string(), text);
        auto d = directives(text);
        auto m = load(path.string(), err);
        ++neg;
        check(!m && !d.error.empty() && err.find(d.error) != std::string::npos, "negative: " + name,
              "expected: '" + d.error + "'  got: '" + (m ? std::string("(no error)") : err) + "'");
    }
    std::printf("hir tests: %d/%d passed (%d programs run, %d negative; %lld heap objects had their desc header validated at birth+death; "
                "rc-opt equivalence removed %u pairs)\n",
                count - fails, count, runs, neg, descObjs, rcPairs);
    return fails;
}

} // namespace saqut::driver
