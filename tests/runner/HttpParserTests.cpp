// The HTTP request parser on its own (src/runtime/http_request_parser.h): the list of
// docs/research/native-libraries.md §4, every cut of every sample, pipelining and a random
// corruption run. The input ends at an unreadable page, so a read past it ends the process.
#include "runner/Tests.h"

#include "runtime/http_request_parser.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace saqut::driver {

namespace {

using namespace saqut::rt;

int gFailures = 0, gChecks = 0;

void check(bool ok, const std::string &what, const std::string &detail = {}) {
    ++gChecks;
    if (ok)
        return;
    ++gFailures;
    if (gFailures <= 40)
        std::printf("  [FAIL] http: %s %s\n", what.c_str(), detail.c_str());
}

std::string shown(const std::string &text) {
    std::string out;
    for (char c : text.substr(0, 120))
        out += c == '\r' ? "\\r" : c == '\n' ? "\\n" : std::string(1, c);
    return out;
}

// A copy of the piece that ends where the next page cannot be read.
class Guarded {
  public:
    Guarded() {
        page_ = static_cast<size_t>(sysconf(_SC_PAGESIZE));
        size_ = page_ * 4096; // the largest sample is about 10 MiB
        base_ = static_cast<char *>(mmap(nullptr, size_ + page_, PROT_READ | PROT_WRITE,
                                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        mprotect(base_ + size_, page_, PROT_NONE);
    }
    ~Guarded() { munmap(base_, size_ + page_); }
    const char *hold(const char *data, size_t size) {
        char *at = base_ + size_ - size;
        std::memcpy(at, data, size);
        return at;
    }

  private:
    size_t page_, size_;
    char *base_;
};

Guarded &guarded() {
    static Guarded memory;
    return memory;
}

struct Outcome {
    HttpParseState state = HttpParseState::NeedMore;
    int status = 0;
    size_t consumed = 0;
    HttpRequestData request;
};

// Feeds `text` in the pieces that `cut` says until the parser stops taking.
template <class Cut>
Outcome parse(const std::string &text, Cut cut, const HttpLimits &limits = {}) {
    HttpRequestParser parser(limits);
    Outcome outcome;
    size_t at = 0;
    while (at < text.size() && outcome.state == HttpParseState::NeedMore) {
        size_t size = std::min(cut(at), text.size() - at), consumed = 0;
        outcome.state = parser.feed(guarded().hold(text.data() + at, size), size, consumed);
        if (consumed > size || (outcome.state == HttpParseState::NeedMore && consumed != size)) {
            check(false, "consumed is off", shown(text));
            break;
        }
        at += consumed;
    }
    outcome.consumed = at;
    outcome.status = parser.refusal().status;
    if (outcome.state == HttpParseState::Complete)
        outcome.request = parser.request();
    return outcome;
}

Outcome whole(const std::string &text, const HttpLimits &limits = {}) {
    return parse(text, [](size_t) { return SIZE_MAX; }, limits);
}

std::string described(const Outcome &o) {
    std::string out = std::to_string(static_cast<int>(o.state)) + " " + std::to_string(o.status) +
                      " " + std::to_string(o.consumed);
    if (o.state != HttpParseState::Complete)
        return out;
    out += "|" + o.request.method + "|" + o.request.path + "|" + o.request.query + "|" +
           std::to_string(o.request.keepAlive) + "|" + o.request.body;
    for (const auto &[name, value] : o.request.headers)
        out += "|" + name + "=" + value;
    return out;
}

// The same answer whether the bytes come at once, in two pieces cut anywhere, or one by one.
void sameHoweverCut(const std::string &text) {
    Outcome expected = whole(text);
    std::string want = described(expected);
    for (size_t cut = 1; cut < text.size(); ++cut) {
        Outcome o = parse(text, [cut](size_t at) { return at < cut ? cut - at : SIZE_MAX; });
        if (described(o) != want) {
            check(false, "cut at " + std::to_string(cut),
                  shown(text) + " -> " + described(o) + " instead of " + want);
            return;
        }
    }
    Outcome single = parse(text, [](size_t) { return size_t(1); });
    check(described(single) == want, "byte by byte",
          shown(text) + " -> " + described(single) + " instead of " + want);
}

const std::string kHost = "Host: a\r\n";

std::string get(const std::string &target, const std::string &more = {}) {
    return "GET " + target + " HTTP/1.1\r\n" + kHost + more + "\r\n";
}
std::string post(const std::string &more, const std::string &body = {}) {
    return "POST /p HTTP/1.1\r\n" + kHost + more + "\r\n" + body;
}
std::string chunked(const std::string &body) {
    return post("Transfer-Encoding: chunked\r\n", body);
}

struct Sample {
    const char *name;
    std::string text;
    std::string path, body;
};

void validSamples() {
    const Sample samples[] = {
        {"plain", get("/"), "/", ""},
        {"query", get("/a/b?x=%41&y"), "/a/b", ""},
        {"decoded once", get("/a%20b"), "/a b", ""},
        {"double encoding stays", get("/%252e%252e/"), "/%2e%2e/", ""},
        {"dots that are no parent", get("/.../..a/a.."), "/.../..a/a..", ""},
        {"absolute form", "GET http://h.test:81/x?q HTTP/1.1\r\nHost: other\r\n\r\n", "/x", ""},
        {"absolute form, no path", "GET http://h HTTP/1.1\r\nHost: h\r\n\r\n", "/", ""},
        {"one empty line first", "\r\n" + get("/"), "/", ""},
        {"ipv6 host", "GET / HTTP/1.1\r\nHost: [::1]:80\r\n\r\n", "/", ""},
        {"1.0 without host", "GET / HTTP/1.0\r\n\r\n", "/", ""},
        {"length", post("Content-Length: 3\r\n", "abc"), "/p", "abc"},
        {"length with spaces", post("Content-Length:  003 \r\n", "abc"), "/p", "abc"},
        {"empty body", post("Content-Length: 0\r\n"), "/p", ""},
        {"chunked", chunked("3\r\nabc\r\nA\r\n0123456789\r\n0\r\n\r\n"), "/p", "abc0123456789"},
        {"chunked with extension and trailer",
         chunked("3;x=y\r\nabc\r\n0;z\r\nT: 1\r\nContent-Type: no\r\n\r\n"), "/p", "abc"},
        {"upper case coding", post("Transfer-Encoding: CHUNKED\r\n", "0\r\n\r\n"), "/p", ""},
        {"expect", post("Expect: 100-Continue\r\nContent-Length: 2\r\n", "hi"), "/p", "hi"},
        {"upgrade is ignored", get("/", "Upgrade: websocket\r\nConnection: upgrade\r\n"), "/", ""},
        {"unusual method", "DELETE /x HTTP/1.1\r\nHost: a\r\n\r\n", "/x", ""},
        {"empty value and obs text", get("/", "A:\r\nB: \xc3\xa9\tz  \r\n"), "/", ""},
    };
    for (const Sample &sample : samples) {
        Outcome o = whole(sample.text);
        check(o.state == HttpParseState::Complete && o.consumed == sample.text.size(), sample.name,
              described(o));
        check(o.request.path == sample.path && o.request.body == sample.body,
              std::string(sample.name) + ": path and body", described(o));
        sameHoweverCut(sample.text);
        // every start of it is unfinished, never refused
        for (size_t end = 0; end < sample.text.size(); ++end) {
            Outcome part = whole(sample.text.substr(0, end));
            if (part.state != HttpParseState::NeedMore) {
                check(false, std::string(sample.name) + ": prefix " + std::to_string(end),
                      described(part));
                break;
            }
        }
    }
    Outcome fields = whole(get("/", "X-A:  1 \t\r\nx-a: 2\r\n"));
    check(described(fields).find("|host=a|x-a=1|x-a=2") != std::string::npos,
          "names lower case, values trimmed, order kept", described(fields));
    Outcome absolute = whole("GET http://h.test:81/x?q=1 HTTP/1.1\r\nHost: other\r\n\r\n");
    check(described(absolute).find("|/x|q=1|1||host=h.test:81") != std::string::npos,
          "the absolute form replaces Host", described(absolute));
    check(whole(get("/")).request.keepAlive, "1.1 keeps");
    check(!whole(get("/", "Connection: close\r\n")).request.keepAlive, "close");
    check(!whole(get("/", "Connection: a, Close\r\n")).request.keepAlive, "close in a list");
    check(!whole("GET / HTTP/1.0\r\nConnection: keep-alive\r\n\r\n").request.keepAlive,
          "1.0 keep-alive is not served");
}

struct Refused {
    const char *name;
    std::string text;
    int status;
};

void refusedSamples() {
    const std::string length = "Content-Length: 3\r\n", coding = "Transfer-Encoding: chunked\r\n";
    const Refused samples[] = {
        // smuggling
        {"length and coding", post(length + coding, "0\r\n\r\n"), 400},
        {"coding and length", post(coding + length, "0\r\n\r\n"), 400},
        {"two lengths", post(length + length, "abc"), 400},
        {"two different lengths", post(length + "Content-Length: 4\r\n", "abcd"), 400},
        {"length list", post("Content-Length: 3, 3\r\n", "abc"), 400},
        {"signed length", post("Content-Length: +3\r\n", "abc"), 400},
        {"negative length", post("Content-Length: -1\r\n"), 400},
        {"length with a space", post("Content-Length: 3 3\r\n", "abc"), 400},
        {"empty length", post("Content-Length:\r\n"), 400},
        {"overflowing length", post("Content-Length: 99999999999999999999999\r\n"), 400},
        {"gzip before chunked", post("Transfer-Encoding: gzip, chunked\r\n", "0\r\n\r\n"), 501},
        {"gzip", post("Transfer-Encoding: gzip\r\n"), 501},
        {"identity", post("Transfer-Encoding: identity\r\n"), 501},
        {"chunked twice", post("Transfer-Encoding: chunked, chunked\r\n", "0\r\n\r\n"), 400},
        {"two codings", post(coding + coding, "0\r\n\r\n"), 400},
        {"coding in 1.0", "POST / HTTP/1.0\r\n" + coding + "\r\n0\r\n\r\n", 400},
        {"space before colon", post("Content-Length : 3\r\n", "abc"), 400},
        {"folded line", get("/", "A: b\r\n c\r\n"), 400},
        {"folded with tab", get("/", "A: b\r\n\tc\r\n"), 400},
        {"space before first field", "GET / HTTP/1.1\r\n " + kHost + "\r\n", 400},
        {"bare LF", "GET / HTTP/1.1\nHost: a\n\n", 400},
        {"bare LF in a field", get("/", "A: b\nB: c\r\n"), 400},
        {"bare LF at the end", "GET / HTTP/1.1\r\n" + kHost + "\n", 400},
        {"bare LF first", "\n" + get("/"), 400},
        {"bare CR", get("/", "A: b\rB: c\r\n"), 400},
        {"bare CR first", "\r" + get("/"), 400},
        {"control byte in a value", get("/", "A: b\x01\r\n"), 400},
        {"delete in a value", get("/", "A: b\x7f\r\n"), 400},
        {"zero byte in a value", get("/", std::string("A: b\0c\r\n", 8)), 400},
        {"control byte in a name", get("/", "A\x01: b\r\n"), 400},
        {"empty name", get("/", ": b\r\n"), 400},
        {"no colon", get("/", "abc\r\n"), 400},
        // chunked bodies
        {"chunk size with 0x", chunked("0x3\r\nabc\r\n0\r\n\r\n"), 400},
        {"signed chunk size", chunked("+3\r\nabc\r\n0\r\n\r\n"), 400},
        {"overflowing chunk size", chunked("ffffffffffffffffff\r\n"), 400},
        {"chunk size line with LF", chunked("3\nabc\r\n0\r\n\r\n"), 400},
        {"space after chunk size", chunked("3 \r\nabc\r\n0\r\n\r\n"), 400},
        {"data longer than the size", chunked("3\r\nabcd\r\n0\r\n\r\n"), 400},
        {"data followed by LF", chunked("3\r\nabc\n0\r\n\r\n"), 400},
        {"LF in an extension", chunked("3;a\nb\r\nabc\r\n0\r\n\r\n"), 400},
        {"control byte in an extension", chunked("3;\x01\r\nabc\r\n0\r\n\r\n"), 400},
        {"bad trailer", chunked("0\r\nno colon\r\n\r\n"), 400},
        {"LF in a trailer", chunked("0\r\nA: b\n\r\n"), 400},
        {"folded trailer", chunked("0\r\nA: b\r\n c\r\n\r\n"), 400},
        {"last chunk without its line", chunked("0\r\n\n"), 400},
        // request line
        {"two spaces", "GET  / HTTP/1.1\r\n" + kHost + "\r\n", 400},
        {"two spaces after the target", "GET /  HTTP/1.1\r\n" + kHost + "\r\n", 400},
        {"space at the end", "GET / HTTP/1.1 \r\n" + kHost + "\r\n", 400},
        {"space at the start", " GET / HTTP/1.1\r\n" + kHost + "\r\n", 400},
        {"tab for a space", "GET\t/ HTTP/1.1\r\n" + kHost + "\r\n", 400},
        {"no version", "GET /\r\n\r\n", 400},
        {"HTTP/9.9", "GET / HTTP/9.9\r\n" + kHost + "\r\n", 505},
        {"HTTP/2.0", "GET / HTTP/2.0\r\n" + kHost + "\r\n", 505},
        {"HTTP/0.9", "GET / HTTP/0.9\r\n" + kHost + "\r\n", 505},
        {"HTTP/2 preface", "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", 505},
        {"RTSP", "OPTIONS / RTSP/1.0\r\n\r\n", 505},
        {"ICE", "SOURCE / ICE/1.0\r\n\r\n", 505},
        {"lower case version", "GET / http/1.1\r\n\r\n", 400},
        {"not HTTP at all", "\x16\x03\x01\x02\r\n", 400},
        {"unknown method", "FOO / HTTP/1.1\r\n" + kHost + "\r\n", 501},
        {"lower case method", "get / HTTP/1.1\r\n" + kHost + "\r\n", 501},
        {"CONNECT", "CONNECT h:443 HTTP/1.1\r\nHost: h\r\n\r\n", 501},
        {"asterisk target", "OPTIONS * HTTP/1.1\r\n" + kHost + "\r\n", 400},
        {"relative target", get("a/b"), 400},
        {"https target", get("https://a/"), 400},
        {"user in the target", get("http://u@a/"), 400},
        {"fragment", get("/a#b"), 400},
        {"non-ASCII target", get("/\xc3\xa9"), 400},
        {"tab in the target", get("/a\tb"), 400},
        {"two empty lines first", "\r\n\r\n" + get("/"), 400},
        // Host
        {"no Host", "GET / HTTP/1.1\r\n\r\n", 400},
        {"two Hosts", get("/", kHost), 400},
        {"two Hosts in 1.0", "GET / HTTP/1.0\r\n" + kHost + kHost + "\r\n", 400},
        {"empty Host", "GET / HTTP/1.1\r\nHost:\r\n\r\n", 400},
        {"Host list", "GET / HTTP/1.1\r\nHost: a, b\r\n\r\n", 400},
        {"Host with a path", "GET / HTTP/1.1\r\nHost: a/b\r\n\r\n", 400},
        {"Host with a user", "GET / HTTP/1.1\r\nHost: u@a\r\n\r\n", 400},
        {"Host with a bad port", "GET / HTTP/1.1\r\nHost: a:x\r\n\r\n", 400},
        // path
        {"parents", get("/a/../../etc"), 400},
        {"encoded parents", get("/%2e%2e%2fsecret.txt"), 400},
        {"encoded slash", get("/..%2fsecret.txt"), 400},
        {"parent at the end", get("/a/%2E%2E"), 400},
        {"zero byte", get("/a%00.png"), 400},
        {"encoded line end", get("/a%0d%0ab"), 400},
        {"bad escape", get("/%zz"), 400},
        {"cut escape", get("/a%2"), 400},
        {"lone percent", get("/%"), 400},
        // Expect
        {"unknown expectation", post("Expect: 200-ok\r\nContent-Length: 1\r\n", "a"), 417},
    };
    for (const Refused &sample : samples) {
        Outcome o = whole(sample.text);
        check(o.state == HttpParseState::Refused && o.status == sample.status, sample.name,
              "status " + std::to_string(o.status) + " state " +
                  std::to_string(static_cast<int>(o.state)));
        sameHoweverCut(sample.text);
    }
}

void expectations() {
    auto fed = [](const std::string &text, bool &waits) {
        HttpRequestParser parser;
        size_t consumed = 0;
        HttpParseState state = parser.feed(text.data(), text.size(), consumed);
        waits = parser.awaitsContinue();
        return state;
    };
    bool waits = false;
    const std::string head = post("Expect: 100-continue\r\nContent-Length: 2\r\n");
    fed(head, waits);
    check(waits, "100-continue is awaited after the head");
    fed(head + "h", waits);
    check(!waits, "not once a byte of the body came");
    fed(head.substr(0, head.size() - 1), waits);
    check(!waits, "not before the head is complete");
    fed(post("Expect: 100-continue\r\nContent-Length: 0\r\n"), waits);
    check(!waits, "not without a body");
    fed("POST / HTTP/1.0\r\nExpect: 100-continue\r\nContent-Length: 2\r\n\r\n", waits);
    check(!waits, "not in 1.0");
    check(whole("POST / HTTP/1.0\r\nExpect: nonsense\r\n\r\n").state == HttpParseState::Complete,
          "1.0 ignores Expect");
}

void limits() {
    auto status = [](const std::string &text) { return whole(text).status; };
    auto completes = [](const std::string &text) {
        return whole(text).state == HttpParseState::Complete;
    };
    // request line: "GET " + target + " HTTP/1.1" is 8000 bytes at the limit
    std::string target = "/" + std::string(8000 - 14, 'a');
    check(completes(get(target)), "a request line of 8000 bytes");
    check(status(get(target + "a")) == 414, "a request line of 8001 bytes");
    check(status("GET /" + std::string(9000, 'a')) == 414, "an endless request line");
    // header section: 64 KiB with the empty line
    auto padded = [](size_t bytes) {
        std::string field = "P: " + std::string(bytes - kHost.size() - 7, 'p') + "\r\n";
        return get("/", field);
    };
    check(completes(padded(65536)), "a header section of 64 KiB");
    check(status(padded(65537)) == 431, "one byte more");
    sameHoweverCut("GET / HTTP/1.1\r\n" + kHost + "A: 1\r\n\r\n");
    std::string fields;
    for (int i = 0; i < 99; ++i)
        fields += "A: 1\r\n";
    check(completes(get("/", fields)), "100 header lines");
    check(status(get("/", fields + "A: 1\r\n")) == 431, "101 header lines");
    // body
    const std::string mega(1 << 20, 'b');
    check(completes(post("Content-Length: 1048576\r\n", mega)), "a body of 1 MiB");
    check(status(post("Content-Length: 1048577\r\n")) == 413, "a length of 1 MiB + 1");
    check(completes(chunked("100000\r\n" + mega + "\r\n0\r\n\r\n")), "a chunk of 1 MiB");
    check(status(chunked("100000\r\n" + mega + "\r\n1\r\nb\r\n0\r\n\r\n")) == 413,
          "chunks of 1 MiB + 1");
    check(status(chunked("100001\r\n" + mega + "b\r\n0\r\n\r\n")) == 413, "a chunk of 1 MiB + 1");
    // framing
    const std::string longText(70000, 'e');
    check(status(chunked("1;" + longText + "\r\na\r\n0\r\n\r\n")) == 400, "an endless extension");
    check(status(chunked("1;" + longText)) == 400, "an unfinished endless extension");
    check(status(chunked("0\r\nT: " + longText + "\r\n\r\n")) == 431, "endless trailers");
    check(status(chunked("0\r\nT: " + longText)) == 431, "an unfinished endless trailer");
    check(completes(chunked("1;" + std::string(60000, 'e') + "\r\na\r\n0\r\n\r\n")),
          "a long extension below the limit");
    std::string tiny;
    for (int i = 0; i < 100000; ++i)
        tiny += "1\r\na\r\n";
    check(completes(chunked(tiny + "0\r\n\r\n")), "100000 chunks of one byte");
    // chunks that are mostly framing
    std::string padding;
    for (int i = 0; i < 200; ++i)
        padding += "1;" + std::string(50000, 'e') + "\r\na\r\n";
    check(status(chunked(padding + "0\r\n\r\n")) == 413, "framing far above the body limit");
}

void pipelining() {
    const std::string first = chunked("3\r\nabc\r\n0\r\nT: 1\r\n\r\n");
    const std::string second = get("/two"), both = first + second;
    Outcome o = whole(both);
    check(o.state == HttpParseState::Complete && o.consumed == first.size() &&
              o.request.body == "abc",
          "the first of two takes only its bytes", described(o));
    for (size_t cut = 1; cut < both.size(); ++cut) {
        Outcome part = parse(both, [cut](size_t at) { return at < cut ? cut - at : SIZE_MAX; });
        if (part.consumed != first.size() || part.state != HttpParseState::Complete) {
            check(false, "two requests cut at " + std::to_string(cut), described(part));
            break;
        }
    }
    HttpRequestParser parser;
    size_t consumed = 0, more = 0;
    parser.feed(both.data(), both.size(), consumed);
    parser.feed(both.data() + consumed, both.size() - consumed, more);
    check(more == 0, "nothing is taken after Complete");
    parser.reset();
    check(parser.feed(both.data() + consumed, both.size() - consumed, more) ==
                  HttpParseState::Complete &&
              parser.request().path == "/two",
          "the second after reset");
    parser.reset();
    const std::string bad = "nonsense\r\n\r\n" + second;
    parser.feed(bad.data(), bad.size(), consumed);
    check(parser.state() == HttpParseState::Refused &&
              parser.feed(bad.data() + consumed, bad.size() - consumed, more) ==
                  HttpParseState::Refused &&
              more == 0,
          "nothing is taken after a refusal");
}

// Valid requests with random bytes changed, put in, cut out and repeated, fed in random pieces.
// Deterministic: the same seed every run. What is accepted must still keep the invariants.
void corruption() {
    const std::string seeds[] = {
        get("/a%20b?c=d", "Connection: close\r\n"),
        post("Content-Length: 5\r\nExpect: 100-continue\r\n", "hello"),
        chunked("3;x=y\r\nabc\r\n10\r\n0123456789abcdef\r\n0\r\nT: 1\r\n\r\n"),
        "GET http://h:1/x HTTP/1.0\r\n\r\n",
    };
    const std::string spices[] = {"\r",
                                  "\n",
                                  "\r\n",
                                  " ",
                                  ":",
                                  "%",
                                  "..",
                                  "/",
                                  "\x00",
                                  "\t",
                                  "0",
                                  "f",
                                  "-1",
                                  "%2e",
                                  ",",
                                  "\xff",
                                  ";",
                                  "Host: b\r\n",
                                  "Content-Length: 1\r\n",
                                  "Transfer-Encoding: chunked\r\n"};
    std::mt19937 random(20261224);
    auto below = [&random](size_t n) { return static_cast<size_t>(random() % n); };
    auto start = std::chrono::steady_clock::now();
    size_t accepted = 0, refused = 0, broken = 0, rounds = 0;
    for (; rounds < 2000000; ++rounds) {
        if (rounds % 1024 == 0 &&
            std::chrono::steady_clock::now() - start > std::chrono::seconds(15))
            break;
        std::string text = seeds[below(std::size(seeds))];
        for (size_t change = 1 + below(4); change > 0; --change) {
            size_t at = below(text.size() + 1);
            const std::string &spice = spices[below(std::size(spices))];
            switch (below(5)) {
            case 0:
                text.insert(at, spice);
                break;
            case 1:
                text.erase(at, 1 + below(8));
                break;
            case 2:
                if (at < text.size())
                    text[at] = static_cast<char>(below(256));
                break;
            case 3:
                text.insert(at, text.substr(at, 1 + below(20)));
                break;
            default:
                text.replace(at, std::min(spice.size(), text.size() - at), spice);
            }
        }
        size_t step = 1 + below(40);
        Outcome o = parse(text, [step](size_t) { return step; });
        if (o.consumed > text.size())
            ++broken;
        if (o.state == HttpParseState::Refused) {
            ++refused;
            broken += o.status < 400 || o.status > 505;
        }
        if (o.state != HttpParseState::Complete)
            continue;
        ++accepted;
        const std::string &path = o.request.path;
        bool fine = !path.empty() && path[0] == '/' && path.find('\0') == std::string::npos &&
                    (path + "/").find("/../") == std::string::npos;
        for (const auto &[name, value] : o.request.headers)
            fine = fine && value.find_first_of(std::string("\r\n\0", 3)) == std::string::npos;
        broken += !fine;
        if (described(whole(text)) != described(o))
            ++broken;
    }
    check(broken == 0, "random corruption", std::to_string(broken) + " broken invariants");
    check(rounds > 2000 && accepted > 0 && refused > 0, "random corruption reaches both ends");
    std::printf("http corruption: %zu rounds, %zu accepted, %zu refused\n", rounds, accepted,
                refused);
}

} // namespace

int httpParserTests() {
    gFailures = gChecks = 0;
    validSamples();
    refusedSamples();
    expectations();
    limits();
    pipelining();
    corruption();
    std::printf("http parser tests: %d checks, %d failed\n", gChecks, gFailures);
    return gFailures;
}

} // namespace saqut::driver
