// Sorting the remarks of `ir --why` out and printing them (driver/WhyReport.h).
#include "driver/WhyReport.h"

#include "driver/HirSource.h"
#include "driver/RemarkText.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <sstream>

namespace saqut::driver {

namespace {

using backend::Remark;

struct Note {
    std::string file;
    unsigned line = 0;
    RemarkText text;
    std::string loop; // of the vectorizer's verdicts: which loop of which LLVM function
};

std::string canonical(const std::string &path) {
    std::error_code failed;
    auto full = std::filesystem::weakly_canonical(std::filesystem::absolute(path), failed);
    return failed ? path : full.string();
}

// A loop has several copies (with and without the checks, in chunks between preemption polls,
// the rest after the vectorized rounds), and LLVM names their header blocks after the one the
// lowering numbered: "f:for.body.5", "f:for.body.5.unchecked".
std::string loopOf(const std::string &region) {
    size_t at = region.find(':');
    while (at != std::string::npos) {
        size_t start = at + 1;
        at = region.find('.', start);
        std::string part = region.substr(start, at == std::string::npos ? at : at - start);
        if (!part.empty() && part.find_first_not_of("0123456789") == std::string::npos)
            break;
    }
    return region.substr(0, at);
}

std::vector<Note> notesOf(const std::vector<Remark> &remarks, const WhyScope &scope,
                          const backend::SourceNames &names) {
    std::set<std::string> own;
    for (const std::string &file : scope.files)
        own.insert(canonical(file));
    std::vector<Note> notes;
    for (const Remark &remark : remarks) {
        std::string file = canonical(remark.file);
        // mutation 921: the lines of the standard library are shown too
        if (remark.line == 0 || (!own.count(file) && compilerMutation() != 921))
            continue;
        // mutation 928: `--fn` does not narrow the list
        if (!scope.functions.empty() && !scope.functions.count(remark.function) &&
            compilerMutation() != 928)
            continue;
        if (auto text = remarkText(remark, names))
            notes.push_back({file, remark.line, *text,
                             remark.pass == "loop-vectorize" ? loopOf(remark.region) : ""});
    }
    return notes;
}

// The copies of a loop report different lines of it (the condition, the first line of the body):
// all belong to the first one, where the loop is written.
void gatherLoops(std::vector<Note> &notes) {
    std::map<std::pair<std::string, std::string>, unsigned> first;
    for (const Note &note : notes)
        if (!note.loop.empty()) {
            auto [at, added] = first.try_emplace({note.file, note.loop}, note.line);
            at->second = std::min(at->second, note.line);
        }
    // mutation 925: each copy keeps its own line
    for (Note &note : notes)
        if (!note.loop.empty() && compilerMutation() != 925)
            note.line = first.at({note.file, note.loop});
}

// What one copy of a loop managed is what the user's loop got (the widest, if several did), and a
// reason replaces the bare verdict.
bool isOutdone(const Note &note, const std::vector<Note> &notes) {
    if (note.loop.empty())
        return false;
    bool bare = note.text.text == "not vectorized";
    return std::any_of(notes.begin(), notes.end(), [&](const Note &other) {
        if (other.loop != note.loop || other.file != note.file)
            return false;
        if (note.text.positive)
            return other.text.width > note.text.width;
        return other.text.positive || (bare && other.text.text != "not vectorized");
    });
}

// The path as it is reached from here, when that is shorter.
std::string shown(const std::string &file) {
    std::error_code failed;
    auto near = std::filesystem::relative(file, std::filesystem::current_path(), failed);
    std::string relative = failed ? std::string() : near.string();
    return relative.empty() || relative.starts_with("..") ? file : relative;
}

std::vector<std::string> linesOf(const std::string &file) {
    std::string text;
    std::vector<std::string> lines;
    if (!readFile(file, text))
        return lines;
    std::istringstream input(text);
    for (std::string line; std::getline(input, line);) {
        size_t start = line.find_first_not_of(" \t");
        line.erase(0, start == std::string::npos ? line.size() : start);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

} // namespace

void printWhy(const std::vector<Remark> &remarks, const WhyScope &scope,
              const backend::SourceNames &names) {
    std::vector<Note> notes = notesOf(remarks, scope, names);
    gatherLoops(notes);
    // file -> line -> the messages, in the order LLVM gave them
    std::map<std::string, std::map<unsigned, std::vector<std::string>>> files;
    for (const Note &note : notes) {
        // mutation 922: a copy of a loop that was not vectorized contradicts the one that was
        if (compilerMutation() != 922 && isOutdone(note, notes))
            continue;
        std::string line = std::string(note.text.positive ? "+ " : "- ") + note.text.text;
        auto &messages = files[note.file][note.line];
        // mutation 924: a message is repeated for every copy of the code
        if (compilerMutation() == 924 ||
            std::find(messages.begin(), messages.end(), line) == messages.end())
            messages.push_back(line);
    }
    if (files.empty()) {
        std::puts("nothing to report: LLVM had no remark about your loops and calls");
        return;
    }
    for (const auto &[file, lines] : files) {
        std::printf("%s\n", shown(file).c_str());
        std::vector<std::string> source = linesOf(file);
        for (const auto &[line, messages] : lines) {
            std::printf("%5u | %s\n", line, line <= source.size() ? source[line - 1].c_str() : "");
            for (const std::string &message : messages)
                std::printf("        %s\n", message.c_str());
        }
    }
}

} // namespace saqut::driver
