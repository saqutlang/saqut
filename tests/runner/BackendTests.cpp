// `saqut-tests all`: every suite, then the built-in LightIR programs.
#include "runner/Tests.h"

#include "backend/Jit.h"
#include "lightir/Parser.h"
#include "runner/BackendPrograms.h"
#include "runner/DebugTests.h"
#include "runner/HeapTests.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace saqut::lir;

namespace saqut::driver {

namespace {

// ================================================================ host side

static int64_t host_write(const char *p, int64_t n) { return (int64_t)fwrite(p, 1, (size_t)n, stdout); }

struct TaskCtx { GcFrameLayout *top = nullptr; };
static int gcSeenCount = -1;
static bool gcRootsOk = false;
static void *gcA, *gcB;
static void gcCallback(TaskCtx *ctx) { // "GC" safepoint: walk the chain
    auto *fr = ctx->top;
    gcSeenCount = fr ? (int)fr->count : -1;
    gcRootsOk = fr && fr->roots[0] == gcA && fr->roots[1] == gcB && fr->prev == nullptr;
}

static int failures = 0;
template <typename T> static void check(const char *what, T got, T want, const std::string &shown) {
    bool ok = got == want;
    failures += !ok;
    std::printf("  [%s] %-30s = %s\n", ok ? "OK  " : "FAIL", what, shown.c_str());
}
static void checkTrue(const char *what, bool ok, const std::string &shown = "") {
    failures += !ok;
    std::printf("  [%s] %-30s %s\n", ok ? "OK  " : "FAIL", what, shown.c_str());
}

} // namespace

int runAllTests(const backend::JitOptions &opts, bool dumpLIR) {
    failures += lirFileTests();
    failures += heapTests();
    failures += httpParserTests();
    failures += hirTests(opts);
    failures += debugTests(opts);
    failures += sqtTests(opts);
    std::string err;
    auto t0 = std::chrono::steady_clock::now();
    auto jit = backend::Jit::create(opts, err);
    if (!jit) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    bool x86 = jit->hostTriple().rfind("x86_64", 0) == 0;

    Module m("saqut_test");
    if (opts.debugger) gSrc = m.addFile("/tmp/test.saq");
    buildFib(m);
    buildSum(m);
    buildDecimal(m);
    buildSwitch(m);
    buildChecked(m);
    buildAtomics(m);
    buildIndirect(m);
    buildIntrinsics(m);
    buildHost(m, x86);
    buildGc(m);

    if (auto errs = verify(m); !errs.empty()) {
        for (auto &e : errs) std::fprintf(stderr, "lir: %s\n", e.c_str());
        return 1;
    }
    if (dumpLIR) std::fputs(print(m).c_str(), stdout);

    // print -> parse -> print must give the same text
    {
        std::string text1 = print(m), perr;
        ParseOptions po;
        po.moduleName = m.name;
        auto m2 = parse(text1, po, perr);
        std::string text2 = m2 ? print(*m2) : "";
        if (!m2 || text1 != text2 || !verify(*m2).empty()) {
            std::fprintf(stderr, "lir round trip failed: %s\n", perr.c_str());
            if (m2) {
                std::ofstream("/tmp/lir_a.lir") << text1;
                std::ofstream("/tmp/lir_b.lir") << text2;
                std::fprintf(stderr, "  to see the difference: diff /tmp/lir_a.lir /tmp/lir_b.lir\n");
            }
            return 1;
        }
    }

    if (!jit->defineHost("host_write", (void *)&host_write, err) || !jit->add(m, err)) {
        std::fprintf(stderr, "saqut: %s\n", err.c_str());
        return 1;
    }

#define GET(var, sig, name)                                                       \
    auto var = jit->get<sig>(name, err);                                          \
    if (!var) { std::fprintf(stderr, "saqut: %s\n", err.c_str()); return 1; }
    GET(fib, int64_t (*)(int64_t), "fib");
    GET(sum, int64_t (*)(const int64_t *, int64_t), "sum_i64");
    GET(invoice, i128 (*)(i128, int64_t, i128), "invoice");
    GET(split, i128 (*)(i128, int64_t), "split");
    GET(decFloor, int64_t (*)(i128), "dec_floor");
    GET(classify, int64_t (*)(int64_t), "classify");
    GET(checkedAdd, int64_t (*)(int64_t, int64_t), "checked_add");
    GET(atomicInc, void (*)(int64_t *, int64_t), "atomic_inc");
    GET(cas, bool (*)(int64_t *, int64_t, int64_t), "cas");
    GET(apply, int64_t (*)(int64_t, int64_t), "apply");
    GET(popcnt, int64_t (*)(int64_t), "popcnt");
    GET(hypotFma, double (*)(double, double), "hypot_fma");
    GET(copy, void (*)(void *, const void *, int64_t), "copy");
    GET(hello, int64_t (*)(), "hello");
    GET(sysGetpid, int64_t (*)(), "sys_getpid");
    GET(gcDemo, int64_t (*)(TaskCtx *, void (*)(TaskCtx *), void *, void *), "gc_demo");
    auto t1 = std::chrono::steady_clock::now();

    std::printf("lir round trip: print -> parse -> print identical (OK)\n");
    std::printf("host     : %s / %s\n", jit->hostTriple().c_str(), jit->hostCPU().c_str());
    std::printf("compile  : %.1f ms (O%u%s)\n", std::chrono::duration<double, std::milli>(t1 - t0).count(),
                opts.optLevel, opts.debugger ? ", debug" : "");

    std::printf("\n-- basic\n");
    {
        auto f0 = std::chrono::steady_clock::now();
        int64_t r40 = fib(40);
        auto f1 = std::chrono::steady_clock::now();
        check("fib(40)", r40, (int64_t)102334155,
              std::to_string(r40) + "  (" + std::to_string(std::chrono::duration<double, std::milli>(f1 - f0).count()) + " ms)");
    }
    std::vector<int64_t> data(10'000'000);
    for (size_t i = 0; i < data.size(); ++i) data[i] = (int64_t)i;
    auto s0 = std::chrono::steady_clock::now();
    int64_t s = sum(data.data(), (int64_t)data.size());
    auto s1 = std::chrono::steady_clock::now();
    check("sum_i64(0..10M)", s, (int64_t)49999995000000,
          std::to_string(s) + "  (" + std::to_string(std::chrono::duration<double, std::milli>(s1 - s0).count()) + " ms)");

    std::printf("\n-- decimal\n");
    i128 price, tax, want, hundred, third, neg;
    parseDecimal("19.99", price);
    parseDecimal("0.18", tax);
    parseDecimal("70.7646", want);
    check("invoice(19.99, 3, 0.18)", invoice(price, 3, tax), want, formatDecimal(invoice(price, 3, tax)));
    parseDecimal("100", hundred);
    parseDecimal("33.333333333333333333", third);
    check("split(100, 3)", split(hundred, 3), third, formatDecimal(split(hundred, 3)));
    parseDecimal("-7.9", neg);
    check("dec_floor(-7.9)", decFloor(neg), (int64_t)-7, std::to_string(decFloor(neg)));

    std::printf("\n-- control flow\n");
    checkTrue("switch", classify(0) == 10 && classify(1) == 20 && classify(5) == 50 && classify(7) == -1,
              "0->10 1->20 5->50 7->-1");
    check("checked_add(1, 2)", checkedAdd(1, 2), (int64_t)3, "3");
    check("checked_add(MAX, 1) overflow", checkedAdd(INT64_MAX, 1), INT64_MIN, "INT64_MIN");
    checkTrue("function table + call_indirect", apply(0, 7) == 49 && apply(1, 7) == 14, "sq(7)=49 twice(7)=14");

    std::printf("\n-- atomic (4 thread)\n");
    int64_t counter = 0;
    {
        std::vector<std::thread> th;
        for (int i = 0; i < 4; ++i) th.emplace_back([&] { atomicInc(&counter, 1'000'000); });
        for (auto &x : th) x.join();
    }
    check("atomic_inc 4 x 1M", counter, (int64_t)4'000'000, std::to_string(counter));
    int64_t cell = 5;
    bool c1 = cas(&cell, 5, 9), c2 = cas(&cell, 5, 11);
    checkTrue("cmpxchg", c1 && !c2 && cell == 9, "5->9 succeeded, 5->11 failed");

    std::printf("\n-- intrinsic\n");
    check("ctpop(0xFF00FF)", popcnt(0xFF00FF), (int64_t)16, std::to_string(popcnt(0xFF00FF)));
    check("sqrt(fma(3,3,4*4))", hypotFma(3, 4), 5.0, std::to_string(hypotFma(3, 4)));
    char src[] = "copied", dst[16] = {};
    copy(dst, src, sizeof src);
    checkTrue("memcpy", !std::strcmp(dst, src), dst);

    std::printf("\n-- host / OS\n");
    int64_t wrote = hello();
    checkTrue("host_write (defineHost)", wrote > 0);
    check("syscall getpid", sysGetpid(), (int64_t)getpid(), std::to_string(sysGetpid()));

    std::printf("\n-- shadow stack\n");
    TaskCtx ctx;
    int objA, objB;
    gcA = &objA;
    gcB = &objB;
    int64_t r = gcDemo(&ctx, gcCallback, gcA, gcB);
    checkTrue("frame seen at the safepoint", gcSeenCount == 2 && gcRootsOk, "count=2, roots correct");
    checkTrue("chain restored on exit", ctx.top == nullptr && r == (int64_t)(intptr_t)gcB);

    std::printf("\n%s\n", failures ? "FAILED" : "all tests passed");
    return failures ? 1 : 0;
}

} // namespace saqut::driver
