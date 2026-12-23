// What every part of the checker works with: the program being checked, the file whose names are
// in scope, the state of the body being checked, and the diagnostics.
#pragma once

#include "compiler/ProgramInfo.h"
#include "compiler/check/BodyState.h"

#include "frontend/Diagnostic.h"

#include <string>
#include <string_view>
#include <unordered_set>

namespace saqut::compiler {

struct CheckContext {
    frontend::DiagnosticSink &sink;
    TypedProgram &program;
    ModuleScope *module = nullptr; // the file whose names are in scope
    BodyState body;
    // Literals and `null` whose type would come from a written type that is unknown: that one is
    // reported, "the type of this literal is not known" would only repeat it.
    std::unordered_set<const frontend::SyntaxNode *> unknownExpected = {};
    bool unknownTypeReported = false; // other unresolved types keep their second message
    // `value` is expected to have a type that could not be resolved.
    void expectUnknown(const frontend::SyntaxNode &value);
    bool expectsUnknown(const frontend::SyntaxNode &value) const {
        return unknownExpected.count(&value) != 0;
    }

    void report(frontend::DiagnosticCode code, const frontend::SyntaxNode &node,
                std::string message, std::string hint = {});
    Ty record(const frontend::SyntaxNode &node, Ty type); // the type of an expression node
    // The editor's completion placeholder (DECISIONS.md K-136).
    bool isProbe(std::string_view name) const { return program.editor && name == kProbeName; }
    void probe(Probe::Kind kind, Ty subject = Ty::Error);
};

// The common base of the checker's parts: short names for the context (no virtual functions).
class CheckerPart {
  protected:
    explicit CheckerPart(CheckContext &context)
        : context_(context), program_(context.program), module_(context.module),
          body_(context.body) {}

    void report(frontend::DiagnosticCode code, const frontend::SyntaxNode &node,
                std::string message, std::string hint = {}) {
        context_.report(code, node, std::move(message), std::move(hint));
    }
    Ty record(const frontend::SyntaxNode &node, Ty type) { return context_.record(node, type); }

    CheckContext &context_;
    TypedProgram &program_;
    ModuleScope *&module_;
    BodyState &body_;
};

} // namespace saqut::compiler
