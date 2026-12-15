// Step 8: deterministic fuzz-like sweep. Every valid example is mutated (token delete / duplicate /
// swap, random byte replace / insert) with a fixed seed. Invariants per variant: no crash or hang
// (progress guard counter stays 0), diagnostic spans inside the file, token + trivia concatenation
// equals the source, error nodes imply an error diagnostic, child spans inside parent spans (issue
// #311).
#include "ParserSupport.h"
#include "TestSupport.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseUnit;

namespace {

namespace fs = std::filesystem;

struct Random {
    unsigned long long state;
    unsigned next(unsigned bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<unsigned>((state >> 33) % bound);
    }
};

std::string mutateOnce(const std::vector<std::string> &pieces, Random &random, int &kind) {
    std::vector<std::string> work = pieces;
    kind = static_cast<int>(random.next(5));
    size_t index = random.next(static_cast<unsigned>(work.size()));
    switch (kind) {
    case 0: // delete a token
        work.erase(work.begin() + index);
        break;
    case 1: // duplicate a token
        work.insert(work.begin() + index, work[index]);
        break;
    case 2: // swap with the next token
        if (index + 1 < work.size())
            std::swap(work[index], work[index + 1]);
        break;
    case 3: // replace one random byte
    case 4: // insert one random byte
        if (work[index].empty())
            work[index] = " ";
        {
            char byte = static_cast<char>(random.next(256));
            size_t at = random.next(static_cast<unsigned>(work[index].size()));
            if (kind == 3)
                work[index][at] = byte;
            else
                work[index].insert(work[index].begin() + at, byte);
        }
        break;
    }
    std::string text;
    for (const std::string &piece : work)
        text += piece;
    return text;
}

// Returns an empty string when every invariant holds, otherwise a description of the first
// violation.
std::string checkInvariants(const std::string &source) {
    Parsed parsed = parseUnit(source);
    const SourceFile &file = *parsed.file;
    if (parsed.tree.progressGuardTrips != 0)
        return "progress guard tripped";
    for (const Diagnostic &diagnostic : parsed.sink.diagnostics())
        if (diagnostic.span.begin > diagnostic.span.end || diagnostic.span.end > file.size())
            return "diagnostic span outside the file";
    DiagnosticSink scratch;
    std::string joined;
    bool lexicalError = false;
    for (const Token &token : lexAll(file, scratch)) {
        joined += token.text;
        lexicalError = lexicalError || token.kind == TokenKind::Error;
    }
    if (joined != file.text())
        return "tokens and trivia do not reproduce the source";
    bool errorNode = lexicalError;
    for (const SyntaxNode *node : collectNodes(*parsed.tree.root)) {
        errorNode = errorNode || node->kind == NodeKind::ErrorExpression ||
                    node->kind == NodeKind::ErrorStatement;
        if (node->span.begin > node->span.end || node->span.end > file.size())
            return std::string("node span outside the file: ") +
                   std::string(nodeKindName(node->kind)) +
                   (node->span.begin > node->span.end ? " begin>end" : " end>size");
        for (const SyntaxNode *child : node->children)
            if (child->span.begin < node->span.begin || child->span.end > node->span.end)
                return std::string("child ") + std::string(nodeKindName(child->kind)) +
                       " outside parent " + std::string(nodeKindName(node->kind));
    }
    if (errorNode && parsed.sink.errorCount() == 0)
        return "error node without an error diagnostic";
    return "";
}

} // namespace

TEST(fuzz_examples_variants) {
    // valid examples are the main corpus (2500 variants each); the invalid ones add recovery paths.
    std::vector<std::string> sources;
    std::vector<size_t> variantCounts;
    for (const char *directory : {"tests/frontend/valid", "tests/frontend/invalid"}) {
        for (const auto &entry : fs::directory_iterator(directory)) {
            if (entry.path().extension() != ".sqt")
                continue;
            std::ifstream stream(entry.path(), std::ios::binary);
            std::stringstream buffer;
            buffer << stream.rdbuf();
            sources.push_back(buffer.str());
            variantCounts.push_back(std::string(directory) == "tests/frontend/valid" ? 2500u
                                                                                     : 1000u);
        }
    }
    REQUIRE(sources.size() >= 18u);
    size_t total = 0, withErrors = 0, violations = 0;
    std::map<std::string, size_t> categories; // violation kind -> count (first sample is reported)
    auto started = std::chrono::steady_clock::now();
    Random random{0x5eed5eedULL};
    for (size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        const std::string &source = sources[sourceIndex];
        const size_t variantsPerFile = variantCounts[sourceIndex];
        DiagnosticSink scratch;
        SourceFile file("f.sqt", source);
        std::vector<std::string> pieces;
        for (const Token &token : lexAll(file, scratch))
            pieces.push_back(std::string(token.text));
        for (size_t i = 0; i < variantsPerFile; ++i) {
            int kind = 0;
            std::string variant = mutateOnce(pieces, random, kind);
            std::string problem = checkInvariants(variant);
            ++total;
            DiagnosticSink counter;
            SourceFile variantFile = SourceFile::load("v.sqt", variant, counter);
            DiagnosticSink parseSink;
            parseSourceUnit(variantFile, parseSink);
            withErrors += parseSink.errorCount() + counter.errorCount() > 0 ? 1 : 0;
            if (!problem.empty())
                ++categories[problem];
            if (!problem.empty() && ++violations <= 5)
                CHECK_EQ(problem + " [mutation " + std::to_string(kind) +
                             "] in: " + variant.substr(0, 200),
                         std::string());
        }
    }
    double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    std::printf("[fuzz] variants=%zu with_errors=%zu violations=%zu seconds=%.1f\n", total,
                withErrors, violations, seconds);
    for (const auto &category : categories)
        std::printf("[fuzz] violation: %s x%zu\n", category.first.c_str(), category.second);
    CHECK(total >= 20000u); // 8 valid files x 2500 alone are 20000
    CHECK_EQ(violations, 0u);
    CHECK(seconds < 120.0);
    CHECK(withErrors > total / 4); // the mutations must really produce broken inputs
}
