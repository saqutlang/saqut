// The std-only memory intrinsics (check/IntrinsicCalls.cpp). Each is a short run of HeavyIR
// instructions, never a call: the std source stays ordinary saQut (DECISIONS.md K-73, K-74, K-78).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class ConversionEmitter;
class CountingEmitter;
class ErrorEmitter;
class ExpressionEmitter;
class FlowEmitter;
class HandleEmitter;
class StringEmitter;
class TextEmitter;
class TypeEmitter;

class IntrinsicEmitter {
  public:
    IntrinsicEmitter(EmitterContext &context, CallSiteEmitter &callSites,
                     ConversionEmitter &conversions, CountingEmitter &counting,
                     ErrorEmitter &errors, ExpressionEmitter &expressions, FlowEmitter &flow,
                     HandleEmitter &handles, StringEmitter &strings, TextEmitter &texts,
                     TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state),
          callSites_(callSites), conversions_(conversions), counting_(counting), errors_(errors),
          expressions_(expressions), flow_(flow), handles_(handles), strings_(strings),
          texts_(texts), types_(types) {}
    Val emitHash(const Val &value);
    Val emitIntrinsic(const frontend::SyntaxNode &node, const FunctionInfo &target,
                      const std::vector<const frontend::SyntaxNode *> &argumentNodes);

  private:
    void emitArrayIntrinsic(Intrinsic kind, std::vector<Val> &arguments);
    void panicOnDecimalOverflow(const frontend::SyntaxNode &node, hir::Value *fits);
    Val emitSerialize(Intrinsic kind, const std::vector<Val> &arguments);
    Val emitStringIntrinsic(Intrinsic kind, const std::vector<Val> &arguments);

    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    CallSiteEmitter &callSites_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ErrorEmitter &errors_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    HandleEmitter &handles_;
    StringEmitter &strings_;
    TextEmitter &texts_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
