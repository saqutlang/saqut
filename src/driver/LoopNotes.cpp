// See LoopNotes.h.
#include "driver/LoopNotes.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>

namespace saqut::driver {

namespace {

using backend::Remark;
using frontend::DiagnosticCode;

// What LLVM said about one loop of the user's.
struct Verdict {
    bool vectorized = false;
    std::vector<SourcePlace> reread;
};

std::string canonical(const std::string &path) {
    std::error_code failed;
    auto full = std::filesystem::weakly_canonical(std::filesystem::absolute(path), failed);
    return failed ? path : full.string();
}

// The smallest loop around the remark.
const LoopSite *siteOf(const Remark &remark, const std::string &file,
                       const std::vector<LoopSite> &sites) {
    SourcePlace at{remark.line, remark.column};
    const LoopSite *found = nullptr;
    for (const LoopSite &site : sites)
        if (site.file == file && site.contains(at) &&
            (found == nullptr || found->begin < site.begin))
            found = &site;
    return found;
}

std::map<const LoopSite *, Verdict> verdicts(const std::vector<Remark> &remarks,
                                             const std::vector<LoopSite> &sites) {
    std::map<const LoopSite *, Verdict> result;
    std::map<std::string, std::string> paths;
    for (const Remark &remark : remarks) {
        auto [path, added] = paths.try_emplace(remark.file);
        if (added)
            path->second = canonical(remark.file);
        const LoopSite *site = siteOf(remark, path->second, sites);
        if (site == nullptr)
            continue;
        Verdict &verdict = result[site];
        if (remark.pass == "loop-vectorize" && remark.kind == Remark::Kind::Passed)
            verdict.vectorized = true;
        else if (remark.pass == "licm" && remark.name.starts_with("LoadWithLoopInvariant"))
            verdict.reread.push_back({remark.line, remark.column});
    }
    return result;
}

void noteLoop(const LoopSite &site, const Verdict &verdict, std::vector<LoopNote> &notes) {
    // mutation 1277: a loop that was made fast is complained about
    if (verdict.vectorized && compilerMutation() != 1277)
        return;
    size_t first = notes.size(); // of this loop
    auto add = [&](const LoopSite::Value &value, DiagnosticCode code, std::string message,
                   std::string hint) {
        for (size_t i = first; i < notes.size(); ++i)
            if (notes[i].message == message)
                return;
        notes.push_back({site.file, value.at, code, std::move(message), std::move(hint)});
    };
    // `a.b` inside `a.b.c` starts at the same place: only the whole of it is worth copying.
    auto partOfLonger = [&](const LoopSite::Value &value) {
        return std::any_of(site.reads.begin(), site.reads.end(), [&](const LoopSite::Value &other) {
            return other.at == value.at && other.text.size() > value.text.size();
        });
    };
    for (const LoopSite::Value &read : site.reads)
        // mutation 1375: the parts of a value are named as well
        if ((!partOfLonger(read) || compilerMutation() == 1375) &&
            std::find(verdict.reread.begin(), verdict.reread.end(), read.at) !=
            verdict.reread.end())
            add(read, DiagnosticCode::RereadInLoop,
                "`" + read.text + "` is read from memory again on every turn of this loop",
                "copy it into a local before the loop, and store the local back after the loop if "
                "the loop changes it");
}

} // namespace

std::vector<LoopNote> loopNotes(const std::vector<Remark> &remarks,
                                const std::vector<LoopSite> &sites) {
    std::vector<LoopNote> notes;
    for (const auto &[site, verdict] : verdicts(remarks, sites))
        noteLoop(*site, verdict, notes);
    std::sort(notes.begin(), notes.end(), [](const LoopNote &a, const LoopNote &b) {
        return std::tie(a.file, a.at, a.message) < std::tie(b.file, b.at, b.message);
    });
    return notes;
}

void printLoopNotes(const std::vector<LoopNote> &notes) {
    for (const LoopNote &note : notes) {
        std::error_code failed;
        auto near = std::filesystem::relative(note.file, std::filesystem::current_path(), failed);
        std::string shown =
            failed || near.empty() || near.string().starts_with("..") ? note.file : near.string();
        std::fprintf(stderr, "%s:%u:%u: note: %s [%.*s]\n  hint: %s\n", shown.c_str(),
                     note.at.first, note.at.second, note.message.c_str(),
                     static_cast<int>(frontend::diagnosticCodeName(note.code).size()),
                     frontend::diagnosticCodeName(note.code).data(), note.hint.c_str());
    }
}

} // namespace saqut::driver
