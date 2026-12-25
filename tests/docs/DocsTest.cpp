// The parts of `saqut docs` over made-up pages: what the real pages do not have today (boxes, a
// topic named like a function, a long answer) is checked here. tests/docs.sh runs this.
#include "docs/Answer.h"
#include "docs/Search.h"
#include "docs/TerminalPage.h"
#include "docs/TextLayout.h"

#include <cstdio>
#include <string>

using namespace saqut::docs;

namespace {

int failures = 0, checks = 0;

void check(const char *name, bool ok, const std::string &detail = "") {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("  [FAIL] docs: %s: %s\n", name, detail.c_str());
    }
}

bool has(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

void rendering() {
    std::string out =
        renderMarkdown(":::tip[Keep it]\nShort.\n:::\n\n:::note\nOther.\n:::\n", false);
    check("boxes are plain text", out == "Tip: Keep it\n\nShort.\n\nNote:\n\nOther.\n", out);
    out = plainText("[`opt<T>`](/optional/) and [`a[0]`](/x/), \\* `x \\| y` **bold**");
    check("links, escapes, emphasis", out == "`opt<T>` and `a[0]`, * `x | y` bold", out);
    out = renderMarkdown("- `int f()`<br />does it\n", false);
    check("br ends the line", out == "  - `int f()`\n    does it\n", out);
    out = renderMarkdown("```saqut title=\"a.sqt\"\nxs[0](1) <br />\n```\n", false);
    check("code stays as written", out == "  a.sqt:\n    xs[0](1) <br />\n", out);
    out = renderMarkdown("| a | b |\n|---|---|\n| long | x |\n| y | z |\n", false);
    check("table columns", out == "  a     b\n  ----  -\n  long  x\n  y     z\n", out);
    std::string cell(70, 'w');
    out = renderMarkdown("| n | " + cell + " and more words here | end |\n|---|---|---|\n", false);
    for (size_t at = 0, end; (end = out.find('\n', at)) != std::string::npos; at = end + 1)
        check("a wide table wraps", end - at <= 2 + kTerminalWidth, out);
    std::string signature = "`" + std::string(60, 's') + "`";
    out = renderMarkdown("| s | gives | fails |\n|---|---|---|\n| " + signature +
                             " | a value that needs some room | when it cannot |\n",
                         false);
    check("columns that would be ribbons are stacked",
          out == "  " + signature +
                     "\n      a value that needs some room\n      fails: when it cannot\n",
          out);
    check("a letter is one column", columns("ışık") == 4);
    out = renderMarkdown("<details>\n<summary>Answer</summary>\n\nyes\n\n</details>\n", false);
    check("details", out == "Answer:\n\nyes\n", out);
    check("bold heading", heading("T", '=', true) == "\033[1mT\033[0m\n=\n");
    check("plain heading", heading("T", '=', false) == "T\n=\n");
}

std::string joined(const std::vector<std::string> &lines) {
    std::string out;
    for (const std::string &line : lines)
        out += line + "|";
    return out;
}

void wrapping() {
    std::string out = joined(wrap("see `f(a, b)` now", 12));
    check("a code span that fits is not broken", out == "see|`f(a, b)`|now|", out);
    std::string exact = "`f(" + std::string(36, 'a') + ", " + std::string(37, 'b') + ")`";
    out = joined(wrap(exact, kTerminalWidth));
    check("a code span of exactly 80 columns", columns(exact) == 80 && out == exact + "|", out);
    std::string longer = "`f(" + std::string(36, 'a') + ", " + std::string(38, 'b') + ")`";
    out = joined(wrap(longer, kTerminalWidth));
    check("a longer code span is broken after a comma",
          out == "`f(" + std::string(36, 'a') + ",|" + std::string(38, 'b') + ")`|", out);
    out = joined(wrap("`struct S { a : int; b : int; }`", 14));
    check("broken after a brace and a semicolon", out == "`struct S {|a : int;|b : int; }`|", out);
    std::string solid = "`" + std::string(90, 's') + " x`";
    out = joined(wrap(solid, kTerminalWidth));
    check("a code span with no place to break stays whole", out == solid + "|", out);
    out = renderMarkdown("| `f(first, second)` | a value that needs a lot of room to be told here |\n"
                         "|---|---|\n| `g(third, fourth)` | and another long explanation of what it does |\n",
                         false);
    check("a column does not break code that fits the terminal",
          has(out, "`f(first, second)`") && has(out, "`g(third, fourth)`"), out);
}

void generics() {
    Library pages({{"one", "- `void shuffle<T>(items : T[])`\n- `struct Pair<A, B>`\n"}},
                  "= Standard Library\none\n");
    check("a generic function has a name", findMember(pages, "shuffle").size() == 1);
    check("a generic struct has a name", findMember(pages, "Pair").size() == 1);
}

void searching() {
    std::string filler;
    for (int i = 0; i < 130; ++i)
        filler += "line\n\n";
    std::string streams = "## stdin\n\n- `int put()`\n\n## stderr\n\n- `int put()`\n";
    std::string clash = "---\ntitle: \"Sleeping\"\n---\ntopic body\n";
    std::string library =
        "## A\n\n- `void sleep()`, `void nap()`\n- Call `not()` here\n\n" + filler;
    std::string other = "| `sleep()` | x |\n\n```saqut\n- `inside()`\n```\n";
    Library pages({{"sleep", clash.c_str()},
                   {"streams", streams.c_str()},
                   {"one-module", library.c_str()},
                   {"two", other.c_str()}},
                  "= Basics\nsleep\n= Standard Library\nstreams\none-module\ntwo\n");

    Answer topic = answer(pages, "sleep", false);
    check("a topic wins over a function", has(topic.out, "topic body"), topic.out);
    check("and the function is named",
          has(topic.out, "There is also a function `sleep`") && has(topic.out, "docs two.sleep"),
          topic.out);
    check("the second name of a list item", findMember(pages, "nap").size() == 1);
    check("code in prose is not a signature", findMember(pages, "not").empty());
    check("code in a fence is not a signature", findMember(pages, "inside").empty());
    check("module alias", findMember(pages, "one.sleep").size() == 1);
    Answer part = answer(pages, "stderr.put", false);
    check("a heading word picks the part", part.code == 0 && !has(part.out, "places"), part.out);
    Answer many = answer(pages, "SLEEP.", false);
    check("a trailing dot names nothing", many.code == 1, many.out);
    Answer longTopic = answer(pages, "Sleeping", false);
    check("a title finds the page", has(longTopic.out, "topic body"), longTopic.out);
    Library big({{"one", library.c_str()}, {"two", other.c_str()}},
                "= Standard Library\none\ntwo\n");
    Answer listed = answer(big, "sleep", false);
    check("too long: only the choices",
          has(listed.out, "Choose one, for example: saqut docs one.sleep") &&
              !has(listed.out, "Page: "),
          listed.out.substr(0, 300));
    Answer chosen = answer(big, "one.sleep", false);
    check("a chosen place is printed however long", has(chosen.out, "Page: one"),
          chosen.out.substr(0, 300));
}

} // namespace

int main() {
    rendering();
    wrapping();
    searching();
    generics();
    std::printf("docs unit: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
