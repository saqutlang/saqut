// The string conversions of `as` (DECISIONS.md L-3.10-3.13, K-73, K-79). The bodies are saQut
// code in std/string.sqt; this class picks their arguments and binds the call (always inlined).
// The byte copies are memory instructions; the two double conversions are the one C++ runtime call
// (L-3.13). The operand is only borrowed, so an owned operand is released after the call.
#pragma once

#include "compiler/CastRules.h"
#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class CountingEmitter;
class ExternEmitter;
class FunctionDeclarations;
class TypeEmitter;

class StringEmitter {
  public:
    StringEmitter(EmitterContext &context, CallSiteEmitter &callSites, CountingEmitter &counting,
                  ExternEmitter &externs, FunctionDeclarations &functions, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          callSites_(callSites), counting_(counting), externs_(externs), functions_(functions),
          types_(types) {}
    // The bodies are saQut code in std/string.sqt (`stringToCodePoints`, `formatInteger`,
    // `parseInteger`); this layer only chooses the arguments and calls them (always inlined). The
    // byte copies are the memory instructions of HirEmitterIntrinsic.cpp; only the two double
    // conversions call the C++ runtime.
    Val emitStringConversion(const frontend::SyntaxNode &node, CastAction action, const Val &value,
                             Ty from, Ty to);
    Val emitElementText(const frontend::SyntaxNode &node, const Val &value);
    hir::Value *emitStringSlice(hir::Value *text, hir::Value *from, hir::Value *count);
    hir::Value *emitStringToBytes(hir::Value *text);
    hir::Value *emitBytesToString(hir::Value *bytes);

  private:
    Val emitFormatInteger(const Val &value, Ty from, std::string_view mode);
    Val emitParseInteger(const frontend::SyntaxNode &node, const Val &value, Ty to,
                         std::string_view mode);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    CallSiteEmitter &callSites_;
    CountingEmitter &counting_;
    ExternEmitter &externs_;
    FunctionDeclarations &functions_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
