// The label of a signature and the place of each parameter in it.
#pragma once

#include "compiler/Compiler.h"
#include "compiler/ProgramInfo.h"
#include "language/Analysis.h"

#include <string>
#include <vector>

namespace saqut::language {

// `head(a, b)tail`, remembering where `a` and `b` stand.
CallSignature composedSignature(const std::string &head, const std::vector<std::string> &parameters,
                                const std::string &tail = {});

// A function, method or constructor of the program as its source writes it; `skipFirst`: the
// `self` or `type` parameter of a std member is not an argument. `bindings`: what the receiver says
// about the type parameters; a type that names one is written with the argument instead.
CallSignature declaredSignature(const compiler::CheckedProgram &checked,
                                const compiler::FunctionInfo &function, bool skipFirst = false,
                                const compiler::TypeBindings &bindings = {});

} // namespace saqut::language
