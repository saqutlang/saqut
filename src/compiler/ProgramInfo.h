// The result of the type-checking stage (issue #312). The checker fills a TypedProgram; the HIR
// emitter only reads it and assumes the program is well typed. Types: compiler/Types.h.
#pragma once

#include "compiler/BuiltinMembers.h"
#include "compiler/Types.h"
#include "frontend/SyntaxTree.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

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
    std::string externName;   // builtins: the runtime function that implements it
    size_t overloadIndex = 0; // 0 for the first function of a name; the HIR symbol gets ".N"
};

struct TypedProgram {
    std::vector<std::unique_ptr<FunctionInfo>> functions; // user functions in source order
    std::vector<std::unique_ptr<FunctionInfo>> builtins;  // print(string), print(int)
    // every function of a name (overloads, #309 round 7), in declaration order
    std::unordered_map<std::string, std::vector<FunctionInfo *>> byName;
    std::vector<std::unique_ptr<StructInfo>> structs; // in source order
    std::unordered_map<std::string, StructInfo *> structsByName;
    std::vector<std::unique_ptr<EnumInfo>> enums;
    std::unordered_map<std::string, EnumInfo *> enumsByName;
    // Member nodes naming an enum member (`Color.Red`): its value
    std::unordered_map<const frontend::SyntaxNode *, int64_t> enumValues;
    std::unordered_map<const frontend::SyntaxNode *, Ty> types; // every checked expression node
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *> callTargets;
    // Member nodes that name a built-in member (`a.length`, `int.create`)
    std::unordered_map<const frontend::SyntaxNode *, BuiltinMember> builtinMembers;
    // Member nodes that read or write a struct field: the field's index
    std::unordered_map<const frontend::SyntaxNode *, int> fieldIndices;
    StructInfo *errorStruct = nullptr; // the built-in `Error { message : string }`
    std::unordered_set<const frontend::SyntaxNode *> errorCalls; // `Error("...")` call nodes
    FunctionInfo *main = nullptr;
};

} // namespace saqut::compiler
