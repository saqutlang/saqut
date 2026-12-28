// See HintActions.h.
#include "language/HintActions.h"

#include "language/FeatureSupport.h"

#include <set>

namespace saqut::language {

namespace json = llvm::json;
using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SourceSpan;
using frontend::SyntaxNode;

namespace {

class Fixes {
  public:
    Fixes(const frontend::SourceFile &file, const std::string &uri, json::Array &actions)
        : file_(file), lines_(file.text()), uri_(uri), actions_(actions) {}

    void semicolon(const frontend::Diagnostic &problem) {
        // other hints of this code ask for another spelling, which has its own fix
        if (problem.fixText.empty() && problem.suggestion == "add `;` at the end of the statement")
            add(problem, "Add `;`", problem.span.begin, problem.span.begin, ";", true);
    }

    // Behind a character that is no saQut the `;` would not help.
    bool isAfterBadCharacter(const frontend::Diagnostic &problem,
                             const std::vector<frontend::Diagnostic> &all) const {
        for (const frontend::Diagnostic &other : all)
            if (other.code == DiagnosticCode::UnexpectedCharacter &&
                other.span.file == file_.id() &&
                lines_.positionAt(other.span.begin).line ==
                    lines_.positionAt(problem.span.begin).line)
                return true;
        return false;
    }

    void unusedImport(const frontend::Diagnostic &problem, const SyntaxNode &unit) {
        for (const SyntaxNode *item : unit.children) {
            if (item->kind != NodeKind::Import)
                continue;
            std::vector<const SyntaxNode *> names;
            for (const SyntaxNode *child : item->children)
                if (child->kind == NodeKind::ImportSpecifier)
                    names.push_back(child);
            for (size_t i = 0; i < names.size(); ++i) {
                if (!(names[i]->span == problem.span))
                    continue;
                SourceSpan gone = names[i]->span;
                if (names.size() == 1)
                    gone = wholeLines(item->span);
                else if (i + 1 < names.size())
                    gone.end = names[i + 1]->span.begin;
                else
                    gone.begin = names[i - 1]->span.end;
                add(problem, "Remove unused import `" + std::string(names[i]->text) + "`",
                    gone.begin, gone.end, "", true);
                return;
            }
        }
    }

    void ignoredResult(const frontend::Diagnostic &problem) {
        size_t end = problem.span.end;
        if (end > file_.size())
            return;
        std::string_view text = file_.text();
        size_t line = text.rfind('\n', problem.span.begin);
        line = line == std::string_view::npos ? 0 : line + 1;
        std::string indent(text.substr(line, text.find_first_not_of(" \t", line) - line));
        std::string newline = text.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";
        std::string name = mentions("e") ? "failure" : "e";
        std::string handler = " catch " + name + " {" + newline + indent + "    print(" + name +
                              ".message);" + newline + indent + "}";
        add(problem, "Handle the failure with `catch " + name + " { }`", end, end, handler, false);
        if (problem.suggestion.starts_with("pass the failure up"))
            add(problem, "Pass the failure up with `?`", end, end, "?", false);
    }

  private:
    // The lines of a statement that has them to itself, with their ending.
    SourceSpan wholeLines(SourceSpan span) const {
        std::string_view text = file_.text();
        size_t begin = span.begin;
        while (begin > 0 && (text[begin - 1] == ' ' || text[begin - 1] == '\t'))
            --begin;
        size_t end = span.end;
        while (end < text.size() && (text[end] == ' ' || text[end] == '\t' || text[end] == '\r'))
            ++end;
        bool alone =
            (begin == 0 || text[begin - 1] == '\n') && (end == text.size() || text[end] == '\n');
        if (!alone)
            return span;
        return {span.file, begin, end < text.size() ? end + 1 : end};
    }

    bool mentions(std::string_view name) const {
        ParsedText parsed = parseText(file_.name(), file_.text());
        for (const SyntaxNode *node : frontend::collectNodes(*parsed.tree.root))
            if (node->text == name)
                return true;
        return false;
    }

    void add(const frontend::Diagnostic &problem, const std::string &title, size_t begin,
             size_t end, const std::string &text, bool preferred) {
        if (!titles_.insert(title + std::to_string(begin)).second)
            return;
        std::vector<TextChange> change = {{{file_.id(), begin, end}, text}};
        json::Object changes{{uri_, changesJson(lines_, change)}};
        actions_.push_back(
            json::Object{{"title", jsonText(title)},
                         {"kind", "quickfix"},
                         {"isPreferred", preferred},
                         {"diagnostics", json::Array{diagnosticJson(lines_, problem)}},
                         {"edit", json::Object{{"changes", std::move(changes)}}}});
    }

    const frontend::SourceFile &file_;
    LineIndex lines_;
    const std::string &uri_;
    json::Array &actions_;
    std::set<std::string> titles_;
};

} // namespace

json::Value withHintActions(json::Value actions, const Analysis &analysis,
                            const frontend::SourceFile &file, size_t begin, size_t end,
                            const std::string &uri) {
    json::Array *list = actions.getAsArray();
    if (!list)
        return actions;
    LineIndex lines(file.text());
    uint32_t first = lines.positionAt(begin).line, last = lines.positionAt(end).line;
    Fixes fixes(file, uri, *list);
    for (const frontend::Diagnostic &problem : analysis.problems()) {
        if (problem.span.file != file.id() || lines.positionAt(problem.span.begin).line > last ||
            lines.positionAt(problem.span.end).line < first)
            continue;
        if (problem.code == DiagnosticCode::ExpectedSemicolon &&
            !fixes.isAfterBadCharacter(problem, analysis.problems()))
            fixes.semicolon(problem);
        else if (problem.code == DiagnosticCode::UnusedImport)
            fixes.unusedImport(problem, *analysis.checked().sources().modules[file.id()].unit);
        else if (problem.code == DiagnosticCode::IgnoredResult)
            fixes.ignoredResult(problem);
    }
    return actions;
}

} // namespace saqut::language
