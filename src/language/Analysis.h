// What an editor asks about a program, answered from one check of it (compiler::checkProgram). The
// language server (src/language/LanguageServer.*) speaks JSON-RPC and only calls this interface;
// the answers know nothing about the protocol. Positions are byte offsets into the file's text; the
// server converts to the editor's UTF-16 columns.
//
// An Analysis is immutable: an edit makes a new one. Pointers and spans it hands out live as long
// as it does.
#pragma once

#include "compiler/Compiler.h"
#include "driver/ModuleLoader.h"
#include "frontend/SourceFile.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace saqut::language {

// A place in a file. `isStandard`: the file is an embedded std/*.sqt, it does not exist on disk.
struct Location {
    const frontend::SourceFile *file = nullptr;
    frontend::SourceSpan span;
    bool isStandard = false;
};

struct Definition {
    Location name;        // the declared name itself
    Location declaration; // the whole declaration (function with its body, variable, field, ...)
};

struct Hover {
    frontend::SourceSpan span; // the name under the cursor
    std::string signature;     // saQut source text, e.g. `int area(shape : Shape)`
    std::string documentation; // the comment directly above the declaration (commentAbove)
    std::string body;          // the inside of the type of the name (HoverBody.h); may be empty
};

enum class SymbolKind {
    Function,
    Method,
    Constructor,
    Struct,
    Class,
    Interface,
    Enum,
    EnumMember,
    Field,
    Constant,
    Variable,
    Parameter,
    TypeParameter,
    Module,
    Keyword,
    File,
    Folder
};

// One entry of a file's outline; members of a type are its children.
struct Symbol {
    std::string name;
    std::string detail; // type or signature
    SymbolKind kind = SymbolKind::Function;
    frontend::SourceSpan nameSpan;
    frontend::SourceSpan span;
    std::vector<Symbol> children;
};

// A replacement of `span` with `text` (an empty span inserts).
struct TextChange {
    frontend::SourceSpan span;
    std::string text;
};

// What may stand at the cursor, for names that are not in scope yet (language/AutoImport.h).
enum class CompletionSlot { None, Value, Type, NewType };

struct Completion {
    std::string name; // the text to insert
    std::string detail;
    std::string documentation;
    SymbolKind kind = SymbolKind::Function;
    // what it replaces; absent: the word at the cursor
    std::optional<frontend::SourceSpan> replace = std::nullopt;
    bool retrigger = false; // ask again once it is inserted (a directory)
    // An automatic import: the module it comes from, the edits that import it and its place
    // behind the names in scope.
    std::string origin = {};
    std::string sortText = {};
    std::vector<TextChange> additionalEdits = {};
};

// One way to call what the cursor is in the arguments of.
struct CallSignature {
    std::string label; // `int area(shape : Shape)`
    std::string documentation;
    std::vector<std::pair<size_t, size_t>> parameters; // [begin, end) of each in `label`
    bool variadic = false;                             // the last one takes any number
};

struct SignatureHelp {
    std::vector<CallSignature> signatures; // every overload
    size_t signature = 0;                  // the one that fits the arguments written so far
    size_t argument = 0;                   // the argument the cursor is in
};

class Analysis {
  public:
    // Loads `entryPath` and its imports through `reader` (unsaved text first, then the disk) and
    // checks them. Never fails: what is wrong is in problems(). The entry needs no `main`, and a
    // file with syntax errors is still analyzed as far as its tree allows.
    static std::unique_ptr<Analysis> analyze(const std::string &entryPath,
                                             driver::SourceReader reader);

    // Every diagnostic, of all files. A diagnostic's file is sources().fileById(span.file).
    const std::vector<frontend::Diagnostic> &problems() const;
    // The loaded file with this path (as the reader received it); null when it is not part of the
    // program.
    const frontend::SourceFile *file(const std::string &path) const;
    const compiler::CheckedProgram &checked() const { return checked_; }

    std::optional<Definition> definitionAt(const frontend::SourceFile &file, size_t offset) const;
    std::optional<Hover> hoverAt(const frontend::SourceFile &file, size_t offset) const;
    // Every use of the entity under the cursor in the loaded files, its declaration first.
    std::vector<Location> referencesAt(const frontend::SourceFile &file, size_t offset) const;
    // The declared name of the entity under the cursor, when other files can use it: not a
    // local, a parameter or a type parameter.
    std::optional<Location> sharedDeclarationAt(const frontend::SourceFile &file,
                                                size_t offset) const;
    std::vector<Symbol> symbols(const frontend::SourceFile &file) const;
    // What can be written at `offset`: members after a `.`, otherwise the names in scope and
    // keywords; inside the quotes of an import path the modules, files and directories. The editor
    // filters by the typed prefix. `typed`: the character that opened the list, 0 when it was asked
    // for; `"` and `/` open one in an import path only.
    // `slot`, when given, receives what else may stand there.
    std::vector<Completion> completionsAt(const frontend::SourceFile &file, size_t offset,
                                          char typed = 0, CompletionSlot *slot = nullptr) const;

    // The signatures of the innermost call whose arguments hold `offset`.
    std::optional<SignatureHelp> signaturesAt(const frontend::SourceFile &file,
                                              size_t offset) const;

  private:
    explicit Analysis(compiler::CheckedProgram checked) : checked_(std::move(checked)) {}
    compiler::CheckedProgram checked_;
};

// The text as `saqut fmt` writes it; nothing when it does not parse. Needs no checked program.
std::optional<std::string> formattedText(const std::string &text, const std::string &name);

} // namespace saqut::language
