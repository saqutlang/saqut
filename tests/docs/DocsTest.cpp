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
    std::string left = "`f(first : int, second : int, third : int)`";
    std::string right = "`g(fourth : int, fifth : int, sixth : int)`";
    out = renderMarkdown("| a | b |\n|---|---|\n| " + left + " | " + right + " |\n", false);
    check("a column does not break code that fits the terminal", has(out, left) && has(out, right),
          out);
}

void generics() {
    Library pages({{"one", "- `void shuffle<T>(items : T[])`\n- `struct Pair<A, B>`\n"}},
                  "= Standard Library\none\n");
    check("a generic function has a name", findMember(pages, "shuffle").size() == 1);
    check("a generic struct has a name", findMember(pages, "Pair").size() == 1);
}

// The new form of a reference page: a heading over a `saqut signature` block names an entry.
void entries() {
    auto block = [](const std::string &code) {
        return "\n```saqut signature\n" + code + "\n```\n";
    };
    std::string page = "## Reference\n\n### Server" + block("struct Server {}") +
                       "serverBody\n\n- `notListed` is prose\n\n#### Server.accept" +
                       block("int accept()") + "acceptBody\n\n### Fetch struct" +
                       block("struct Fetch {}") + "fetchBody\n\n#### Fetch.accept" +
                       block("int accept()") +
                       "otherBody\n\n### Plain\n\nno signature\n\n"
                       "## Guide\n\nguideBody\n\n- `int old()`\n";
    Library pages({{"web", page.c_str()}}, "= Standard Library\nweb\n");
    Answer method = answer(pages, "server.accept", false);
    check("a method by its whole name, alone",
          has(method.out, "acceptBody") && !has(method.out, "serverBody") &&
              !has(method.out, "fetchBody"),
          method.out);
    Answer type = answer(pages, "Server", false);
    check("a type with its methods and no more",
          has(type.out, "serverBody") && has(type.out, "acceptBody") && !has(type.out, "fetchBody"),
          type.out);
    Answer both = answer(pages, "accept", false);
    check("a method name alone finds every type",
          has(both.out, "is in 2 places") && has(both.out, "saqut docs Server.accept") &&
              has(both.out, "saqut docs Fetch.accept"),
          both.out);
    check("the page as qualifier", findMember(pages, "web.accept").size() == 2);
    check("the first word of a heading", findMember(pages, "Fetch").size() == 1);
    check("a heading without a signature is no name", findMember(pages, "Plain").empty());
    check("a list inside an entry declares nothing", findMember(pages, "notListed").empty());
    Answer old = answer(pages, "old", false);
    check("an entry hides a list that names it again",
          findMember(pages, "Fetch.accept").size() == 1 && findMember(pages, "Server").size() == 1);
    Library cased({{"web", "### Get\n\n```saqut signature\nstruct Get {}\n```\n\n### get\n\n"
                           "```saqut signature\nint get()\n```\n\n## Guide\n\n- `get()`\n"}},
                  "= Standard Library\nweb\n");
    check("the case picks between two names", findMember(cased, "Get").size() == 1 &&
                                                  findMember(cased, "web.get").size() == 1 &&
                                                  findMember(cased, "GET").size() == 2);
    check("a list outside entries still does",
          has(old.out, "guideBody") && !has(old.out, "acceptBody"), old.out);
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
    entries();
    generics();
    std::printf("docs unit: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
