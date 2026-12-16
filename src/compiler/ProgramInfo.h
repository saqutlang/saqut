// Semantic types and the result of the type-checking stage (issue #312). The checker fills a
// TypedProgram; the HIR emitter only reads it and assumes the program is well typed.
#pragma once

#include "frontend/SyntaxTree.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

// The scalar/string types of the first milestone. Error is the type of a broken expression: it
// silences follow-up diagnostics.
enum class Ty { Error, Void, Bool, Byte, Int, Uint, Long, Ulong, Double, String };

const char *tyName(Ty type);
bool isIntegerTy(Ty type);
bool isSignedIntegerTy(Ty type);
bool isNumericTy(Ty type);
unsigned bitsOf(Ty type); // integer/double width

struct FunctionInfo {
    std::string name;
    Ty returnType = Ty::Void;
    std::vector<Ty> parameters;
    std::vector<std::string> parameterNames;
    // Set by the checker: parameter i is assigned somewhere in the body. Only such a parameter gets
    // an owned local copy in the HIR; the others stay borrowed (HANDOFF #39).
    std::vector<bool> assignedParameters;
    const frontend::SyntaxNode *node = nullptr; // null for builtins
    bool builtin = false;
    std::string externName; // builtins: the runtime function that implements it
};

struct TypedProgram {
    std::vector<std::unique_ptr<FunctionInfo>> functions; // user functions in source order
    std::vector<std::unique_ptr<FunctionInfo>> builtins;  // print(string), print(int)
    std::unordered_map<std::string, FunctionInfo *> byName;
    std::unordered_map<const frontend::SyntaxNode *, Ty> types; // every checked expression node
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *> callTargets;
    FunctionInfo *main = nullptr;
};

} // namespace saqut::compiler
