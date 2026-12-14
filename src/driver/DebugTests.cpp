// Debug sözleşmesi testleri (docs/heavyir-debug.md):
//  - lldb ve llvm-dwarfdump ZORUNLU bağımlılıktır: yoksa açık mesajla başarısız olunur (atlanmaz).
//  - Her tests/hir programının AOT -g derlemesi (-O0 ve -O2) llvm-dwarfdump --verify ile 0 hata.
//  - Debug bayrağı kapalı: DWARF ve .saqut_debug yok, tip tanımlayıcıları (desc.*) var.
//  - .saqut_debug içeriği (JIT'te sembolden, AOT'de bölümden).
//  - lldb toplu mod senaryoları (AOT ve JIT): breakpoint, frame variable, yapay değişkenler, bt, finish, next.
//  - docs/heavyir-debug.md eşleme tablosunda her HeavyIR tip türünün satırı olmalı.
#include "driver/DebugTests.h"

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

// Komutu çalıştır, çıktısını topla (timeout ile; lldb asılı kalırsa test başarısız olur)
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
    // SAQUT_TEST_HIDE_TOOL=lldb: aracın yokluğunu taklit eder (yokluk yolunun kendi testi için)
    if (const char *h = std::getenv("SAQUT_TEST_HIDE_TOOL"); h && !std::strcmp(h, name)) return false;
    for (auto &dir : {"/usr/bin", "/usr/local/bin", "/bin"})
        if (fs::exists(fs::path(dir) / name)) return true;
    return runCmd({"sh", "-c", std::string("command -v ") + name}).code == 0;
}

std::string selfExe() { return fs::read_symlink("/proc/self/exe").string(); }

// lldb çıktısında, sırayla aranan metinler; ilk bulunamayanı döner (boş = hepsi bulundu)
std::string expectInOrder(const std::string &out, const std::vector<std::string> &want) {
    size_t pos = 0;
    for (auto &w : want) {
        auto p = out.find(w, pos);
        if (p == std::string::npos) return w;
        pos = p + w.size();
    }
    return "";
}

// "stop reason = step over" duraklarındaki panel.sqt satırları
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

    // ---- docs tablosu: her HeavyIR tip türünün satırı
    {
        std::ifstream in(root / "docs" / "heavyir-debug.md");
        std::stringstream ss;
        ss << in.rdbuf();
        std::string doc = ss.str();
        for (unsigned k = 0; k < hir::TYPE_KIND_COUNT; ++k) {
            std::string row = std::string("\n| `") + hir::typeKindName((hir::TypeKind)k) + "` |";
            check(doc.find(row) != std::string::npos, std::string("docs/heavyir-debug.md: '") + hir::typeKindName((hir::TypeKind)k) + "' satırı",
                  "tip türü → DWARF eşleme tablosunda satır yok");
        }
    }

    // ---- zorunlu araçlar
    bool haveLldb = toolExists("lldb"), haveDwarf = toolExists("llvm-dwarfdump") && toolExists("llvm-readelf");
    check(haveLldb, "lldb mevcut", "lldb bulunamadı: debug testleri için ZORUNLU bağımlılık (kurulum: sudo pacman -S lldb)");
    check(haveDwarf, "llvm-dwarfdump/llvm-readelf mevcut", "LLVM araçları bulunamadı: ZORUNLU bağımlılık (pacman -S llvm)");

    char tmpl[] = "/tmp/saqut-dbg-XXXXXX";
    std::string tmp = mkdtemp(tmpl) ? tmpl : "/tmp";
    std::string exe = selfExe();
    backend::JitOptions bo = opts;

    // ---- AOT: her program -g ile derlenir, DWARF doğrulanır (-O0 ve -O2)
    unsigned built = 0;
    if (haveDwarf)
        for (auto &e : fs::directory_iterator(root / "tests" / "hir")) {
            if (e.path().extension() != ".hir") continue;
            for (unsigned O : {0u, 2u}) {
                bo.debugger = true;
                bo.optLevel = O;
                std::string out = tmp + "/" + e.path().stem().string() + "_O" + std::to_string(O);
                if (hirBuild(e.path().c_str(), bo, out.c_str()) != 0) {
                    check(false, e.path().filename().string() + " AOT -g -O" + std::to_string(O), "derleme başarısız");
                    continue;
                }
                ++built;
                auto r = runCmd({"llvm-dwarfdump", "--verify", out});
                check(r.code == 0 && r.out.find("No errors.") != std::string::npos,
                      e.path().filename().string() + " -O" + std::to_string(O) + ": llvm-dwarfdump --verify", r.out.substr(0, 600));
            }
        }

    // ---- debug bayrağı kapalı/açık: DWARF ve .saqut_debug sadece -g ile; desc her zaman
    std::string panel = (root / "tests" / "hir" / "panel.hir").string();
    std::string aotDbg = tmp + "/panel_dbg", aotNoDbg = tmp + "/panel_nodbg";
    bo.optLevel = 0;
    bo.debugger = true;
    bool okDbg = hirBuild(panel.c_str(), bo, aotDbg.c_str()) == 0;
    bo.debugger = false;
    bool okNo = hirBuild(panel.c_str(), bo, aotNoDbg.c_str()) == 0;
    check(okDbg && okNo, "panel.hir AOT (-g ve -g'siz)", "derleme başarısız");
    if (okDbg && okNo && haveDwarf) {
        auto sd = runCmd({"llvm-readelf", "-S", "-s", aotDbg}), sn = runCmd({"llvm-readelf", "-S", "-s", aotNoDbg});
        // runtime libsaqutrt.a'nın kendi DWARF'ı olabilir; bizim CU'yu dwarfdump'tan ararız
        auto dd = runCmd({"llvm-dwarfdump", "--debug-info", aotDbg}), dn = runCmd({"llvm-dwarfdump", "--debug-info", aotNoDbg});
        check(sd.out.find(".saqut_debug") != std::string::npos && sd.out.find("__saqut_debug") != std::string::npos,
              "-g: .saqut_debug bölümü ve __saqut_debug sembolü var", "");
        check(dd.out.find("DW_AT_name\t(\"panel.sqt\")") != std::string::npos, "-g: panel.sqt derleme birimi DWARF'ta", "");
        check(sn.out.find(".saqut_debug") == std::string::npos && dn.out.find("\"panel.sqt\"") == std::string::npos,
              "-g'siz: panel için DWARF ve .saqut_debug yok", "");
        check(sn.out.find("desc.Panel") != std::string::npos && sn.out.find("desc.Rect") != std::string::npos,
              "-g'siz: tip tanımlayıcıları (desc.*) yine üretildi", "");
        auto rr = runCmd({aotNoDbg});
        check(rr.code == 0 && rr.out.find("1200") != std::string::npos, "-g'siz AOT programı çalışır", rr.out);
    }

    // ---- .saqut_debug içeriği (JIT: sembolden)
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
        jo.debugger = false; // GDB kaydı gerekmez; sadece bölüm içeriği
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
        if (!h) why = "__saqut_debug bulunamadı: " + perr + jerr;
        else {
            auto *te = reinterpret_cast<const Ent *>(h + 1);
            auto *fe = te + h->typeCount;
            const void *descPanel = jit->lookup("desc.Panel", jerr);
            if (std::memcmp(h->magic, "SQDBG\0\0\0", 8) || h->version != 1) why = "başlık (magic/version)";
            else if (h->typeCount != 2 || h->fnCount != 2) why = "kayıt sayıları " + std::to_string(h->typeCount) + "/" + std::to_string(h->fnCount);
            else if (std::string(te[1].a) != "Panel" || std::string(te[1].b) != "class" || te[1].c != descPanel ||
                     std::string(te[1].d) != "Panel")
                why = "Panel tip kaydı (ad/tür/desc eşlemesi)";
            else if (std::string(te[0].b) != "struct" || std::string(te[0].a) != "Rect") why = "Rect tip kaydı";
            else if (std::string(fe[0].a) != "Panel.rect" || std::string(fe[0].b) != "method" ||
                     std::string(fe[0].c ? (const char *)fe[0].c : "") != "Panel_rect" || std::string(fe[0].d) != "Panel")
                why = "Panel.rect fonksiyon kaydı";
            else {
                // desc eşlemesi gerçekten nesne başlığındaki adresle aynı tanımlayıcı mı?
                auto *d = static_cast<const rt::TypeDesc *>(descPanel);
                if (d->version != rt::TYPEDESC_VERSION || d->kind != rt::KIND_OBJ || std::string(d->name) != "Panel")
                    why = "desc.Panel içeriği";
            }
        }
        check(why.empty(), ".saqut_debug v1 içeriği (JIT)", why);
    }

    // ---- lldb senaryoları (AOT ve JIT)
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
                check(miss.empty(), tag + what, "bulunamadı: '" + miss + "'\n" + o.substr(0, 3000));
            };
            inOrder(".sqt satırında breakpoint", {"stop reason = breakpoint", "at panel.sqt:21"});
            inOrder("frame variable: tamsayı ve opt (null/dolu)",
                    {"(lldb) frame variable\n", "(saqut::Panel *) empty = NULL", "(saqut::Panel *) some = 0x", "(long) area = 0"});
            inOrder("string metin olarak", {"frame variable *title", "len = 3", "bytes = \"ana\""});
            inOrder("array len/cap ve elemanları", {"frame variable *kids", "len = 2", "cap = 2", "parray 2 kids->data", "[0] = 0x", "[1] = 0x"});
            inOrder("obj alanları görünen adlarla", {"frame variable *root", "title = 0x", "rect = (x = 0, y = 0, w = 40, h = 30)", "kids = 0x", "parent = NULL"});
            inOrder("iç içe alan tamsayısı", {"frame variable root->rect.w", "= 40"});
            inOrder("metot breakpoint + bt görünen adla", {"Panel.area(self=0x", "at panel.sqt:11", "bt 2", "Panel.area(self=", "main at panel.sqt:23"});
            // Panel.area içinde: r görünür, yapay $t1 ve derleyici ara değişkenleri görünmez, self listede değil
            auto areaPos = o.find("Panel.area(self=0x");
            auto fv = areaPos == std::string::npos ? std::string::npos : o.find("(lldb) frame variable\n", areaPos);
            std::string areaVars = fv == std::string::npos ? "" : o.substr(fv, o.find("(lldb)", fv + 5) - fv);
            check(areaVars.find("(saqut::Rect) r = (x = 0, y = 0, w = 40, h = 30)") != std::string::npos, tag + "metotta yerel struct", areaVars);
            check(areaVars.find("t1") == std::string::npos && areaVars.find(" c1 ") == std::string::npos &&
                      areaVars.find("self") == std::string::npos,
                  tag + "yapay değişkenler (t1, derleyici geçicileri, self) listede yok", areaVars);
            inOrder("self adıyla erişilir (yapay object pointer)", {"frame variable *self", "title = 0x", "kids = 0x"});
            inOrder("finish dönüş değeri", {"finish", "Return value: (long) $", "= 1200"});
            auto steps = stepLines(o);
            std::vector<int> want{24, 25, 26, 27};
            std::string got;
            for (int l : steps) got += std::to_string(l) + " ";
            check(steps == want, tag + "next adım dizisi 24 25 26 27", "alınan: " + got);
        }
    }

    fs::remove_all(tmp);
    std::printf("debug testleri: %d/%d geçti (%u AOT -g derlemesi DWARF doğrulamasından geçti)\n", count - fails, count, built);
    return fails;
}

} // namespace saqut::driver
