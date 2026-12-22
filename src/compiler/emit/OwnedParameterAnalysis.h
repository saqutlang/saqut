// Owned constructor parameters (DECISIONS.md K-111, docs/heavyir-ownership.md part d). A
// constructor parameter of a reference type that the body stores whole into one field
// (`this.f = p`) or hands to `super(...)` is `owned`: the caller passes a +1 and the init function
// moves it. This class decides which parameters qualify.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class OwnedParameterAnalysis {
  public:
    explicit OwnedParameterAnalysis(EmitterContext &context)
        : context_(context), program_(context.program) {}
    std::vector<OwnedParameter> ownedConstructorParameters(const FunctionInfo *constructor,
                                                           Ty classType);

  private:
    bool isOwnedSuperArgument(const frontend::SyntaxNode &statement, std::string_view name);

    EmitterContext &context_;
    const TypedProgram &program_;
};

} // namespace saqut::compiler::emit
