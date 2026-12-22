#include "runner/Tests.h"

#include "driver/HirSource.h"
#include "lightir/Parser.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

using namespace saqut::lir;

namespace saqut::driver {

// .lir file tests:
//   examples/*.lir   -> must parse, verify, and print -> parse -> print must be identical
//   tests/neg/*.lir  -> first line "; ERROR: <expected text>"; that error must be produced
//   (including line:column)
int lirFileTests() {
    namespace fs = std::filesystem;
    int fails = 0, count = 0;
    auto files = [](const fs::path &dir) {
        std::vector<fs::path> v;
        if (fs::exists(dir))
            for (auto &e : fs::directory_iterator(dir))
                if (e.path().extension() == ".lir")
                    v.push_back(e.path());
        std::sort(v.begin(), v.end());
        return v;
    };
    auto check = [&](bool ok, const std::string &what, const std::string &detail) {
        ++count;
        fails += !ok;
        if (!ok)
            std::printf("  [FAIL] %s\n         %s\n", what.c_str(), detail.c_str());
    };
    // first error: a parse error or the verifier's first message
    auto firstError = [](const std::string &text, const std::string &name,
                         std::unique_ptr<Module> &out) {
        ParseOptions po;
        po.moduleName = name;
        std::string err;
        out = parse(text, po, err);
        if (!out)
            return err;
        auto errs = verify(*out);
        return errs.empty() ? std::string() : errs[0];
    };

    for (auto &path : files(fs::path(SAQUT_SOURCE_DIR) / "examples")) {
        std::string text;
        readFile(path.string(), text);
        std::unique_ptr<Module> m;
        std::string e = firstError(text, path.filename(), m);
        if (!e.empty()) {
            check(false, path.filename().string(), e);
            continue;
        }
        std::string t1 = print(*m), perr;
        ParseOptions po;
        po.moduleName = m->name;
        auto m2 = parse(t1, po, perr);
        check(m2 && print(*m2) == t1, path.filename().string() + " round trip",
              perr.empty() ? "text differs" : perr);
    }
    unsigned neg = 0;
    for (auto &path : files(fs::path(SAQUT_SOURCE_DIR) / "tests" / "neg")) {
        std::string text;
        readFile(path.string(), text);
        const std::string tag = "; ERROR: ";
        std::string want =
            text.rfind(tag, 0) == 0 ? text.substr(tag.size(), text.find('\n') - tag.size()) : "";
        std::unique_ptr<Module> m;
        std::string got = firstError(text, path.filename(), m);
        ++neg;
        check(!want.empty() && got.find(want) != std::string::npos,
              "negative: " + path.filename().string(),
              "expected: '" + want + "'  got: '" + (got.empty() ? "(no error)" : got) + "'");
    }
    std::printf("lir file tests: %d/%d passed (%u negative)\n", count - fails, count, neg);
    return fails;
}

} // namespace saqut::driver
