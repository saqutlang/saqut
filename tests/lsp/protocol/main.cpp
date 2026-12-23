// Unit tests of the language server's parts that need no checker: positions, URIs, document
// changes, the protocol form of hand made answers, and the message framing.
#include "language/DocumentStore.h"
#include "language/Positions.h"
#include "language/ProtocolConversion.h"
#include "language/Uri.h"
#include "support/MessageStream.h"

#include <llvm/Support/raw_ostream.h>

#include <chrono>
#include <cstdio>
#include <thread>
#include <unistd.h>

using namespace saqut;
using namespace saqut::language;
namespace json = llvm::json;

namespace {

int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                       \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

std::string text(const json::Value &value) {
    std::string out;
    llvm::raw_string_ostream(out) << value;
    return out;
}

bool same(const json::Value &value, const char *expected) {
    llvm::Expected<json::Value> wanted = json::parse(expected);
    if (!wanted) {
        llvm::consumeError(wanted.takeError());
        return false;
    }
    if (value == *wanted)
        return true;
    std::printf("  got      %s\n  expected %s\n", text(value).c_str(), text(*wanted).c_str());
    return false;
}

bool at(const LineIndex &lines, size_t offset, uint32_t line, uint32_t character) {
    Position position = lines.positionAt(offset);
    return position.line == line && position.character == character;
}

void testPositions() {
    // "ı" is 2 bytes and 1 unit, the emoji 4 bytes and 2 units
    std::string source = "a\xC4\xB1\xF0\x9F\x98\x80z\r\nb\rc\n";
    LineIndex lines(source);
    CHECK(at(lines, 0, 0, 0));
    CHECK(at(lines, 1, 0, 1));
    CHECK(at(lines, 3, 0, 2));
    CHECK(at(lines, 5, 0, 2)); // inside the emoji
    CHECK(at(lines, 7, 0, 4));
    CHECK(at(lines, 8, 0, 5));
    CHECK(at(lines, 9, 0, 5)); // between CR and LF
    CHECK(at(lines, 10, 1, 0));
    CHECK(at(lines, 12, 2, 0)); // after a lone CR
    CHECK(at(lines, 14, 3, 0));
    CHECK(at(lines, 1000, 3, 0));
    CHECK(lines.offsetAt({0, 0}) == 0);
    CHECK(lines.offsetAt({0, 2}) == 3);
    CHECK(lines.offsetAt({0, 3}) == 3); // inside the surrogate pair
    CHECK(lines.offsetAt({0, 4}) == 7);
    CHECK(lines.offsetAt({0, 99}) == 8); // before CRLF
    CHECK(lines.offsetAt({1, 1}) == 11);
    CHECK(lines.offsetAt({99, 0}) == source.size());
    LineIndex empty("");
    CHECK(empty.offsetAt({0, 5}) == 0 && at(empty, 3, 0, 0));
    std::string broken = "x\xC4\ny\xF0\x9F";
    LineIndex cut(broken);
    CHECK(at(cut, 2, 0, 2));
    CHECK(at(cut, broken.size(), 1, 3));
    CHECK(cut.offsetAt({1, 2}) == 5);
}

void testUris() {
    std::string path = "/a dir/\xC4\x9F#%?.sqt";
    std::string uri = uriFromPath(path);
    CHECK(uri == "file:///a%20dir/%C4%9F%23%25%3F.sqt");
    CHECK(pathFromUri(uri) == path);
    CHECK(pathFromUri("file://localhost/x.sqt") == std::string("/x.sqt"));
    CHECK(pathFromUri("file:///x%3a%zz%2") == std::string("/x:%zz%2"));
    CHECK(!pathFromUri("untitled:Untitled-1"));
    CHECK(!pathFromUri("file://server/share"));
    CHECK(!pathFromUri("file://"));
    CHECK(!pathFromUri("file:///a%00b"));
    CHECK(standardUri("std/array.sqt") == "saqut-std:/array.sqt");
    CHECK(standardFileFromUri("saqut-std:/array.sqt") == std::string("std/array.sqt"));
    CHECK(!standardFileFromUri(uri));
}

bool apply(std::string &document, const char *change) {
    llvm::Expected<json::Value> value = json::parse(change);
    if (!value) {
        llvm::consumeError(value.takeError());
        return false;
    }
    return applyContentChange(document, *value);
}

void testChanges() {
    std::string document = "one\r\ntwo\r\n";
    CHECK(apply(document, R"({"range":{"start":{"line":0,"character":1},
                                       "end":{"line":1,"character":2}},"text":"X"})"));
    CHECK(document == "oXo\r\n");
    CHECK(apply(document, R"({"range":{"start":{"line":9,"character":0},
                                       "end":{"line":9,"character":9}},"text":"end"})"));
    CHECK(document == "oXo\r\nend");
    CHECK(apply(document, R"({"text":"whole"})") && document == "whole");
    CHECK(!apply(document, R"({"range":{"start":{"line":0,"character":3},
                                        "end":{"line":0,"character":1}},"text":""})"));
    CHECK(!apply(document, R"({"range":{"start":{"line":-1,"character":0},
                                        "end":{"line":0,"character":1}},"text":""})"));
    CHECK(!apply(document, R"({"range":7,"text":""})"));
    CHECK(!apply(document, R"({})"));
    CHECK(!apply(document, R"(3)"));
    CHECK(document == "whole");
}

void testConversion() {
    frontend::SourceFile file("/p/a b.sqt", "int \xC4\xB1;\nint f() {}\n");
    LineIndex lines(file.text());
    UriOf uriOf = [](const frontend::SourceFile &source, bool isStandard) {
        return isStandard ? standardUri(source.name()) : uriFromPath(source.name());
    };

    frontend::Diagnostic problem;
    problem.severity = frontend::Severity::Warning;
    problem.code = frontend::DiagnosticCode::InvalidUtf8;
    problem.span = file.span(4, 6);
    problem.message = "bad \xC4";
    problem.suggestion = "do this";
    json::Value diagnostic = diagnosticJson(lines, problem);
    CHECK(diagnostic.getAsObject()->getString("message") == "bad \xEF\xBF\xBD\ndo this");
    CHECK(diagnostic.getAsObject()->getInteger("severity") == 2);
    CHECK(same(*diagnostic.getAsObject()->get("range"),
               R"({"start":{"line":0,"character":4},"end":{"line":0,"character":5}})"));

    Definition definition;
    definition.name = {&file, file.span(12, 13), false};
    definition.declaration = {&file, file.span(8, 18), false};
    CHECK(same(definitionJson(definition, uriOf, false),
               R"({"uri":"file:///p/a%20b.sqt",
                   "range":{"start":{"line":1,"character":4},"end":{"line":1,"character":5}}})"));
    CHECK(same(definitionJson(definition, uriOf, true),
               R"([{"targetUri":"file:///p/a%20b.sqt",
                    "targetRange":{"start":{"line":1,"character":0},
                                   "end":{"line":1,"character":10}},
                    "targetSelectionRange":{"start":{"line":1,"character":4},
                                            "end":{"line":1,"character":5}}}])"));
    CHECK(same(definitionJson(Definition{}, uriOf, false), "null"));

    frontend::SourceFile standard("std/array.sqt", "abc");
    std::vector<Location> uses = {{&standard, standard.span(0, 3), true}, {}};
    CHECK(same(locationsJson(uses, uriOf),
               R"([{"uri":"saqut-std:/array.sqt",
                    "range":{"start":{"line":0,"character":0},"end":{"line":0,"character":3}}}])"));

    Hover hover{file.span(12, 13), "int f()", "Does f."};
    CHECK(same(hoverJson(lines, hover),
               R"({"contents":{"kind":"markdown","value":"```saqut\nint f()\n```\n\nDoes f."},
                   "range":{"start":{"line":1,"character":4},"end":{"line":1,"character":5}}})"));

    Symbol member{"x", "int", SymbolKind::Field, file.span(0, 3), file.span(0, 3), {}};
    // a name outside the declared span must widen the range, an empty name must not reach the
    // editor
    Symbol outer{"", "", SymbolKind::Struct, file.span(12, 13), file.span(14, 16), {member}};
    CHECK(same(symbolsJson(lines, {outer}),
               R"([{"name":"?","detail":"","kind":23,
                    "range":{"start":{"line":1,"character":4},"end":{"line":1,"character":8}},
                    "selectionRange":{"start":{"line":1,"character":4},
                                      "end":{"line":1,"character":5}},
                    "children":[{"name":"x","detail":"int","kind":8,
                      "range":{"start":{"line":0,"character":0},"end":{"line":0,"character":3}},
                      "selectionRange":{"start":{"line":0,"character":0},
                                        "end":{"line":0,"character":3}}}]}])"));

    CHECK(same(completionsJson(lines, {{"len", "int", "", SymbolKind::Field},
                                       {"while", "", "loop", SymbolKind::Keyword}}),
               R"([{"label":"len","kind":5,"detail":"int"},
                   {"label":"while","kind":14,"documentation":"loop"}])"));
}

struct Read {
    std::vector<std::string> messages;
    size_t bad = 0;
};

// Feeds the chunks to a stream through a pipe, pausing between them, and reads to the end.
Read readChunks(const std::vector<std::string> &chunks) {
    int ends[2];
    Read result;
    if (::pipe(ends) != 0)
        return result;
    std::thread writer([&] {
        for (const std::string &chunk : chunks) {
            for (size_t done = 0; done < chunk.size();) {
                ssize_t count = ::write(ends[1], chunk.data() + done, chunk.size() - done);
                if (count <= 0)
                    break;
                done += size_t(count);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        ::close(ends[1]);
    });
    MessageStream stream(ends[0], -1);
    while (std::optional<json::Value> message = stream.read())
        result.messages.push_back(text(*message));
    result.bad = stream.badMessages();
    // a broken stream may leave the writer blocked
    char rest[4096];
    while (::read(ends[0], rest, sizeof rest) > 0) {
    }
    writer.join();
    ::close(ends[0]);
    return result;
}

std::string frame(const std::string &body) {
    return "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

void testMessageStream() {
    std::string one = frame(R"({"a":1})");
    std::vector<std::string> bytes;
    for (char c : one)
        bytes.push_back(std::string(1, c));
    CHECK(readChunks(bytes).messages == std::vector<std::string>{R"({"a":1})"});
    CHECK(readChunks({one + frame("[2]")}).messages.size() == 2);
    CHECK(readChunks({"content-LENGTH: 2\r\nContent-Type: x\r\n\r\n{}"}).messages.size() == 1);
    CHECK(readChunks({}).messages.empty());
    CHECK(readChunks({one.substr(0, one.size() - 1)}).messages.empty());

    for (const char *header :
         {"Content-Length: -5", "Content-Length: abc", "Content-Length: 2x", "Content-Length:",
          "Length: 2", "Content-Length: 99999999999999999999999", "Content-Length: 268435457"})
        CHECK(readChunks({std::string(header) + "\r\n\r\n{}" + one}).messages.empty());
    CHECK(readChunks({std::string(100000, 'x'), "\r\n\r\n" + one}).messages.empty());

    Read bad = readChunks({frame("{ nope") + frame("") + frame("\"\xC4\"") + one});
    CHECK(bad.messages.size() == 1 && bad.bad == 3);
    Read deep = readChunks({frame(std::string(1000000, '[')) + one});
    CHECK(deep.messages.size() == 1 && deep.bad == 1);
    // brackets inside a string do not nest
    CHECK(readChunks({frame("\"\\\"" + std::string(1000, '[') + "\"")}).messages.size() == 1);
    Read large = readChunks({frame("\"" + std::string(3000000, 'a') + "\"")});
    CHECK(large.messages.size() == 1 && large.messages[0].size() == 3000002);

    int ends[2];
    CHECK(::pipe(ends) == 0);
    MessageStream writer(-1, ends[1]);
    CHECK(writer.write(json::Object{{"a", 1}}));
    char buffer[64];
    ssize_t count = ::read(ends[0], buffer, sizeof buffer);
    CHECK(count > 0 && std::string(buffer, size_t(count)) == one);
    ::close(ends[0]);
    ::close(ends[1]);
    CHECK(!writer.write(json::Object{}));
}

} // namespace

int main() {
    testPositions();
    testUris();
    testChanges();
    testConversion();
    testMessageStream();
    std::printf("language tests: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
