// Which module values each body reads and which functions it calls (DECISIONS.md L-11.5): the
// use graph the initialization and thread analyses walk.
#pragma once

#include "compiler/check/CheckContext.h"

namespace saqut::compiler {

class UseGraphRecorder : private CheckerPart {
  public:
    explicit UseGraphRecorder(CheckContext &context) : CheckerPart(context) {}

    static std::string functionDisplayName(const FunctionInfo &function);
    void beginUseNode(const void *key, const std::string &name);
    void noteRead(const ModuleValueInfo &value, const frontend::SyntaxNode &node, bool isWrite);
    void noteCall(const void *target, const std::string &name);
    void recordCallTarget(const frontend::SyntaxNode &node, FunctionInfo &target);
    void noteMethodCall(const MethodInfo &method);
    void noteConstructorCall(const StructInfo &type);
    void endUseNode() { owner_ = nullptr; }

  private:
    const void *owner_ = nullptr; // the body whose reads and calls are being noted
};

} // namespace saqut::compiler
