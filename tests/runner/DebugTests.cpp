// Debug contract tests (docs/heavyir-debug.md):
//  - lldb and llvm-dwarfdump are REQUIRED dependencies: when missing, the tests fail with a clear message (never skipped).
//  - The AOT -g build of every tests/hir program (-O0 and -O2) has 0 errors under llvm-dwarfdump --verify.
//  - Debug flag off: no DWARF and no .saqut_debug, but the type descriptors (desc.*) exist.
//  - .saqut_debug contents (from the symbol in the JIT, from the section in AOT).
//  - lldb batch-mode scenarios (AOT and JIT): breakpoint, frame variable, artificial variables, bt, finish, next.
//  - docs/heavyir-debug.md must have a row for every HeavyIR type kind in its mapping table.
#include "runner/DebugTests.h"

#include "driver/HirDriver.h"
#include "heavyir/Lower.h"
#include "heavyir/Parser.h"
#include "runtime/rt.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SAQUT_SOURCE_DIR
#define SAQUT_SOURCE_DIR "."
#endif

namespace saqut::driver {

namespace fs = std::filesystem;

namespace {

struct Proc {
    int code;
    std::string out; // stdout + stderr
};

// Run a command and collect its output (with a timeout; if lldb hangs the test fails)
Proc runCmd(const std::vector<std::string> &args, int timeoutSec = 180) {
    std::FILE *f = std::tmpfile();
    std::fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fileno(f), 1);
        dup2(fileno(f), 2);
        std::vector<std::string> full{"timeout", std::to_string(timeoutSec)};
        full.insert(full.end(), args.begin(), args.end());
        std::vector<char *> argv;
        for (auto &a : full) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        execvp("timeout", argv.data());
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    std::string s;
    std::fseek(f, 0, SEEK_SET);
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    std::fclose(f);
    return {WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st), s};
}

bool toolExists(const char *name) {
    // SAQUT_TEST_HIDE_TOOL=lldb: simulates the tool being absent (for the absence path's own test)
    if (const char *h = std::getenv("SAQUT_TEST_HIDE_TOOL"); h && !std::strcmp(h, name)) return false;
    for (auto &dir : {"/usr/bin", "/usr/local/bin", "/bin"})
        if (fs::exists(fs::path(dir) / name)) return true;
    return runCmd({"sh", "-c", std::string("command -v ") + name}).code == 0;
}


// Texts searched for in order in lldb output; returns the first one not found (empty = all found)
std::string expectInOrder(const std::string &out, const std::vector<std::string> &want) {
    size_t pos = 0;
    for (auto &w : want) {
        auto p = out.find(w, pos);
        if (p == std::string::npos) return w;
        pos = p + w.size();
    }
    return "";
}

// The panel.sqt lines at "stop reason = step over" stops
std::vector<int> stepLines(const std::string &out) {
    std::vector<int> v;
    std::istringstream in(out);
    std::string line;
    bool armed = false;
    std::regex at(R"(panel\.sqt:(\d+):)");
    while (std::getline(in, line)) {
        if (line.find("stop reason = step over") != std::string::npos) { armed = true; continue; }
        std::smatch m;
        if (armed && std::regex_search(line, m, at)) {
            v.push_back(std::stoi(m[1]));
            armed = false;
        }
    }
    return v;
}

} // namespace

int debugTests(const backend::JitOptions &opts) {
    int fails = 0, count = 0;
    auto check = [&](bool ok, const std::string &what, const std::string &detail) {
        ++count;
        if (!ok) {
            ++fails;
            std::printf("  [FAIL] %s\n         %s\n", what.c_str(), detail.c_str());
        }
    };
    fs::path root(SAQUT_SOURCE_DIR);

    // ---- docs table: a row for every HeavyIR type kind
    {
        std::ifstream in(root / "docs" / "heavyir-debug.md");
        std::stringstream ss;
        ss << in.rdbuf();
        std::string doc = ss.str();
        for (unsigned k = 0; k < hir::TYPE_KIND_COUNT; ++k) {
            std::string row = std::string("\n| `") + hir::typeKindName((hir::TypeKind)k) + "` |";
            check(doc.find(row) != std::string::npos, std::string("docs/heavyir-debug.md: '") + hir::typeKindName((hir::TypeKind)k) + "' row",
                  "the type kind has no row in the DWARF mapping table");
        }
    }

    // ---- required tools
    bool haveLldb = toolExists("lldb"), haveDwarf = toolExists("llvm-dwarfdump") && toolExists("llvm-readelf");
    check(haveLldb, "lldb is available", "lldb not found: a REQUIRED dependency for the debug tests (install: sudo pacman -S lldb)");
    check(haveDwarf, "llvm-dwarfdump/llvm-readelf are available", "LLVM tools not found: a REQUIRED dependency (pacman -S llvm)");

    char tmpl[] = "/tmp/saqut-dbg-XXXXXX";
    std::string tmp = mkdtemp(tmpl) ? tmpl : "/tmp";
    std::string exe = SAQUT_BINARY; // the lldb scenarios of the JIT debug `saqut run`
    if (access(exe.c_str(), X_OK) != 0) // counted only when it fails: without it nothing below means anything
        check(false, "the saqut binary is there", "not found: " + exe);
    backend::JitOptions bo = opts;

    // ---- AOT: every program is built with -g and its DWARF verified (-O0 and -O2)
    unsigned built = 0;
    if (haveDwarf)
        for (auto &e : fs::directory_iterator(root / "tests" / "hir")) {
            if (e.path().extension() != ".hir") continue;
            for (unsigned O : {0u, 2u}) {
                bo.debugger = true;
                bo.optLevel = O;
                std::string out = tmp + "/" + e.path().stem().string() + "_O" + std::to_string(O);
                if (hirBuild(e.path().c_str(), bo, out.c_str()) != 0) {
                    check(false, e.path().filename().string() + " AOT -g -O" + std::to_string(O), "build failed");
                    continue;
                }
                ++built;
                auto r = runCmd({"llvm-dwarfdump", "--verify", out});
                check(r.code == 0 && r.out.find("No errors.") != std::string::npos,
                      e.path().filename().string() + " -O" + std::to_string(O) + ": llvm-dwarfdump --verify", r.out.substr(0, 600));
            }
        }

    // ---- debug flag off/on: DWARF and .saqut_debug only with -g; desc always
    std::string panel = (root / "tests" / "hir" / "panel.hir").string();
    std::string aotDbg = tmp + "/panel_dbg", aotNoDbg = tmp + "/panel_nodbg";
    bo.optLevel = 0;
    bo.debugger = true;
    bool okDbg = hirBuild(panel.c_str(), bo, aotDbg.c_str()) == 0;
    bo.debugger = false;
    bool okNo = hirBuild(panel.c_str(), bo, aotNoDbg.c_str()) == 0;
    check(okDbg && okNo, "panel.hir AOT (with and without -g)", "build failed");
    if (okDbg && okNo && haveDwarf) {
        auto sd = runCmd({"llvm-readelf", "-S", "-s", aotDbg}), sn = runCmd({"llvm-readelf", "-S", "-s", aotNoDbg});
        // the runtime libsaqutrt.a may have its own DWARF; we look for our CU in the dwarfdump output
        auto dd = runCmd({"llvm-dwarfdump", "--debug-info", aotDbg}), dn = runCmd({"llvm-dwarfdump", "--debug-info", aotNoDbg});
        check(sd.out.find(".saqut_debug") != std::string::npos && sd.out.find("__saqut_debug") != std::string::npos,
              "-g: the .saqut_debug section and the __saqut_debug symbol exist", "");
        check(dd.out.find("DW_AT_name\t(\"panel.sqt\")") != std::string::npos, "-g: the panel.sqt compile unit is in DWARF", "");
        check(sn.out.find(".saqut_debug") == std::string::npos && dn.out.find("\"panel.sqt\"") == std::string::npos,
              "without -g: no DWARF and no .saqut_debug for panel", "");
        check(sn.out.find("desc.Panel") != std::string::npos && sn.out.find("desc.Rect") != std::string::npos,
              "without -g: type descriptors (desc.*) are still generated", "");
        auto rr = runCmd({aotNoDbg});
        check(rr.code == 0 && rr.out.find("1200") != std::string::npos, "the AOT program without -g runs", rr.out);
    }

    // ---- .saqut_debug contents (JIT: from the symbol)
    {
        std::string text, perr, jerr;
        std::ifstream in(panel);
        std::stringstream ss;
        ss << in.rdbuf();
        hir::ParseOptions po;
        auto m = hir::parse(ss.str(), po, perr);
        hir::LowerOptions lo;
        lo.debug = true;
        auto lm = m ? hir::lower(*m, lo) : nullptr;
        backend::JitOptions jo = opts;
        jo.debugger = false; // no GDB registration needed; only the section contents
        auto jit = lm ? backend::Jit::create(jo, jerr) : nullptr;
        bool ok = jit != nullptr;
        for (auto &[n, a] : rt::symbols())
            if (ok) ok = jit->defineHost(n, a, jerr);
        if (ok) ok = jit->add(*lm, jerr);
        struct Hdr {
            char magic[8];
            uint32_t version, typeCount, fnCount, pad;
        };
        struct Ent {
            const char *a, *b;
            const void *c;
            const char *d;
        };
        auto *h = ok ? static_cast<const Hdr *>(jit->lookup("__saqut_debug", jerr)) : nullptr;
        std::string why;
        if (!h) why = "__saqut_debug not found: " + perr + jerr;
        else {
            auto *te = reinterpret_cast<const Ent *>(h + 1);
            auto *fe = te + h->typeCount;
            const void *descPanel = jit->lookup("desc.Panel", jerr);
            if (std::memcmp(h->magic, "SQDBG\0\0\0", 8) || h->version != 1) why = "header (magic/version)";
            else if (h->typeCount != 2 || h->fnCount != 2) why = "record counts " + std::to_string(h->typeCount) + "/" + std::to_string(h->fnCount);
            else if (std::string(te[1].a) != "Panel" || std::string(te[1].b) != "class" || te[1].c != descPanel ||
                     std::string(te[1].d) != "Panel")
                why = "Panel type record (name/kind/desc mapping)";
            else if (std::string(te[0].b) != "struct" || std::string(te[0].a) != "Rect") why = "Rect type record";
            else if (std::string(fe[0].a) != "Panel.rect" || std::string(fe[0].b) != "method" ||
                     std::string(fe[0].c ? (const char *)fe[0].c : "") != "Panel_rect" || std::string(fe[0].d) != "Panel")
                why = "Panel.rect function record";
            else {
                // is the desc mapping really the same descriptor as the address in the object header?
                auto *d = static_cast<const rt::TypeDesc *>(descPanel);
                if (d->version != rt::TYPEDESC_VERSION || d->kind != rt::KIND_OBJ || std::string(d->name) != "Panel")
                    why = "desc.Panel contents";
            }
        }
        check(why.empty(), ".saqut_debug v1 contents (JIT)", why);
    }

    // ---- lldb scenarios (AOT and JIT)
    if (haveLldb && okDbg) {
        const std::string scriptPath = tmp + "/panel.lldb";
        auto writeScript = [&](bool jit) {
            std::ofstream s(scriptPath);
            if (jit) s << "settings set plugin.jit-loader.gdb.enable on\n";
            s << "breakpoint set -f panel.sqt -l 21\n"
                 "breakpoint set -f panel.sqt -l 11\n"
                 "run\n"
                 "frame variable\n"
                 "frame variable *title\n"
                 "frame variable *kids\n"
                 "parray 2 kids->data\n"
                 "frame variable *root\n"
                 "frame variable root->rect.w\n"
                 "continue\n"
                 "frame variable\n"
                 "frame variable *self\n"
                 "bt 2\n"
                 "finish\n"
                 "next\n"
                 "next\n"
                 "next\n"
                 "next\n"
                 "kill\n"
                 "quit\n";
        };
        for (bool jit : {false, true}) {
            writeScript(jit);
            std::string tag = jit ? "lldb JIT: " : "lldb AOT: ";
            Proc r = jit ? runCmd({"lldb", "-b", "-s", scriptPath, "--", exe, "run", panel, "--debug", "-O0"})
                         : runCmd({"lldb", "-b", "-s", scriptPath, aotDbg});
            const std::string &o = r.out;
            auto inOrder = [&](const std::string &what, const std::vector<std::string> &want) {
                auto miss = expectInOrder(o, want);
                check(miss.empty(), tag + what, "not found: '" + miss + "'\n" + o.substr(0, 3000));
            };
            inOrder("breakpoint on a .sqt line", {"stop reason = breakpoint", "at panel.sqt:21"});
            inOrder("frame variable: integer and opt (null/filled)",
                    {"(lldb) frame variable\n", "(saqut::Panel *) empty = NULL", "(saqut::Panel *) some = 0x", "(long) area = 0"});
            inOrder("string as text", {"frame variable *title", "len = 3", "bytes = \"ana\""});
            inOrder("array len/cap and elements", {"frame variable *kids", "len = 2", "cap = 2", "parray 2 kids->data", "[0] = 0x", "[1] = 0x"});
            inOrder("obj fields by their visible names", {"frame variable *root", "title = 0x", "rect = (x = 0, y = 0, w = 40, h = 30)", "kids = 0x", "parent = NULL"});
            inOrder("nested field integer", {"frame variable root->rect.w", "= 40"});
            inOrder("method breakpoint + bt with the visible name", {"Panel.area(self=0x", "at panel.sqt:11", "bt 2", "Panel.area(self=", "main at panel.sqt:23"});
            // Inside Panel.area: r is visible; the artificial $t1 and compiler temporaries are not, self is not in the list
            auto areaPos = o.find("Panel.area(self=0x");
            auto fv = areaPos == std::string::npos ? std::string::npos : o.find("(lldb) frame variable\n", areaPos);
            std::string areaVars = fv == std::string::npos ? "" : o.substr(fv, o.find("(lldb)", fv + 5) - fv);
            check(areaVars.find("(saqut::Rect) r = (x = 0, y = 0, w = 40, h = 30)") != std::string::npos, tag + "a struct local in a method", areaVars);
            check(areaVars.find("t1") == std::string::npos && areaVars.find(" c1 ") == std::string::npos &&
                      areaVars.find("self") == std::string::npos,
                  tag + "artificial variables (t1, compiler temporaries, self) are not listed", areaVars);
            inOrder("reachable as self (artificial object pointer)", {"frame variable *self", "title = 0x", "kids = 0x"});
            inOrder("finish return value", {"finish", "Return value: (long) $", "= 1200"});
            auto steps = stepLines(o);
            std::vector<int> want{24, 25, 26, 27};
            std::string got;
            for (int l : steps) got += std::to_string(l) + " ";
            check(steps == want, tag + "next step sequence 24 25 26 27", "got: " + got);
        }
    }

    fs::remove_all(tmp);
    std::printf("debug tests: %d/%d passed (%u AOT -g builds passed DWARF verification)\n", count - fails, count, built);
    return fails;
}

} // namespace saqut::driver
