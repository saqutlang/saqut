// The result of the type-checking stage (issue #312). The checker fills a TypedProgram; the HIR
// emitter only reads it and assumes the program is well typed. Types: compiler/Types.h.
#pragma once

#include "compiler/BuiltinMembers.h"
#include "compiler/Types.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

struct ModuleScope;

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
    std::string externName;        // builtins: the runtime function that implements it
    size_t overloadIndex = 0;      // 0 for the first function of a name; the HIR symbol gets ".N"
    ModuleScope *module = nullptr; // the file it is declared in
    bool exported = false;
    bool variadic = false; // the last parameter is `...name : T[]` (docs/LANGUAGE.md 4.7)
    // Lambdas (docs/LANGUAGE.md §5): `node` is the Lambda node (same children as a Function).
    // A parameter that some lambda captures gets a local copy like an assigned one, so the lambda
    // can reach it through a stack reference (LANGUAGE 5.8).
    bool isLambda = false;
    std::vector<bool> capturedParameters;
    struct Capture {
        std::string name;
        Ty type; // a function type: the bound value is copied; otherwise the variable is referenced
    };
    std::vector<Capture> captures; // outer names the body uses, in first-use order
};

// A module-level `const` (docs/LANGUAGE.md 11.1): a compile-time constant with a literal value.
struct ConstantInfo {
    std::string name;
    Ty type;
    const frontend::SyntaxNode *value = nullptr; // the literal (typed by the checker)
    const frontend::SyntaxNode *node = nullptr;  // its Declarator
    ModuleScope *module = nullptr;
    bool exported = false;
};

// One file = one module (HANDOFF #45). Its names: own declarations and imported ones (an import
// adds the exporter's entity under the alias).
struct ModuleScope {
    size_t index = 0; // 0 = the entry file
    const frontend::SourceFile *file = nullptr;
    const frontend::SyntaxNode *unit = nullptr;
    // Import node -> the module it names (an import whose file could not be read is absent)
    std::unordered_map<const frontend::SyntaxNode *, ModuleScope *> importTargets;
    std::unordered_map<std::string, std::vector<FunctionInfo *>> functions;
    std::unordered_map<std::string, StructInfo *> structs;
    std::unordered_map<std::string, EnumInfo *> enums;
    std::unordered_map<std::string, ConstantInfo *> constants;
    std::unordered_set<std::string> exportedTypes; // own structs/enums marked `export`
    std::unordered_set<std::string> ownNames; // everything declared in this file (not imported)
    // HIR symbols of the other files get a prefix: two files may declare the same private name
    std::string symbolPrefix() const;
};

struct TypedProgram {
    std::vector<std::unique_ptr<FunctionInfo>> functions; // user functions in source order
    std::vector<std::unique_ptr<FunctionInfo>> builtins;  // print(string), print(int)
    std::vector<std::unique_ptr<ModuleScope>> modules;    // [0] is the entry file
    std::vector<std::unique_ptr<ConstantInfo>> constants;
    std::vector<std::unique_ptr<StructInfo>> structs; // in source order
    std::vector<std::unique_ptr<EnumInfo>> enums;
    // Name nodes that read a module-level const: the constant
    std::unordered_map<const frontend::SyntaxNode *, const ConstantInfo *> constantReads;
    // Member nodes naming an enum member (`Color.Red`): its value
    std::unordered_map<const frontend::SyntaxNode *, int64_t> enumValues;
    std::unordered_map<const frontend::SyntaxNode *, Ty> types; // every checked expression node
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *> callTargets;
    // Member nodes that name a built-in member (`a.length`, `int.create`)
    std::unordered_map<const frontend::SyntaxNode *, BuiltinMember> builtinMembers;
    // Member nodes that read or write a struct field: the field's index
    std::unordered_map<const frontend::SyntaxNode *, int> fieldIndices;
    std::vector<std::unique_ptr<FunctionInfo>> lambdas;
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *> lambdaInfos; // Lambda nodes
    // Name reads of a variable that some lambda assigns: a call may change it under a borrowed
    // read, so the emitter treats such a read like a container read (RC rules 1, 2)
    std::unordered_set<const frontend::SyntaxNode *> sharedReads;
    StructInfo *errorStruct = nullptr; // the built-in `Error { message : string }`
    std::unordered_set<const frontend::SyntaxNode *> errorCalls; // `Error("...")` call nodes
    FunctionInfo *main = nullptr;
};

} // namespace saqut::compiler
