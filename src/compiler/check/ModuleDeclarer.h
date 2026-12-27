// The declarations of a file as a module (DECISIONS.md L-11): its types, functions and values,
// its imports, and `main`.
#pragma once

#include "compiler/check/StandardLibrary.h"
#include "compiler/check/TypeDeclarer.h"
#include <memory>
#include <string>
#include <unordered_set>

namespace saqut::compiler {

class ModuleDeclarer : private CheckerPart {
  public:
    ModuleDeclarer(CheckContext &context, TypeResolver &types, TypeDeclarer &declarer,
                   StandardLibrary &standard)
        : CheckerPart(context), types_(types), declarer_(declarer), standard_(standard) {}

    void declareBuiltins();
    void declareModuleTypes(ModuleScope &module);
    void declareModuleValues(ModuleScope &module);
    void importNames(ModuleScope &module, bool types);
    // A declaration without a body (ForeignDeclarations.cpp).
    void declareForeignBody(FunctionInfo &info, const frontend::SyntaxNode &node);
    void declareFunction(const frontend::SyntaxNode &node);
    // `extern "library" { ... }` (ExternDeclarations.cpp).
    void declareExternBlock(const frontend::SyntaxNode &block);
    // The `handle` types of a block; before any type of the program is resolved.
    void declareExternHandles(const frontend::SyntaxNode &block);
    void declareExternCloser(const frontend::SyntaxNode &handle);
    // Handles do not leave their file (ExternExposure.cpp).
  public:
    void rejectExposedHandles(ModuleScope &module);
    // the `struct`s of the `extern` blocks (ExternStructs.cpp)
    void declareExternStruct(const frontend::SyntaxNode &node);
    void resolveExternStruct(StructInfo &info);
    void layOutExternStruct(StructInfo &info);
    void checkOffsets(const StructInfo &info);
    void rejectOverlappingText(const StructInfo &info);

    void checkMain(const frontend::SyntaxNode &unit);

  private:
    std::unique_ptr<FunctionInfo> resolveExternSignature(const frontend::SyntaxNode &node);
    void registerExtern(std::unique_ptr<FunctionInfo> info, const frontend::SyntaxNode &node,
                        std::vector<FunctionInfo *> &declared);
    void declareModuleValue(const frontend::SyntaxNode &declarator, bool exported, bool isConst);
    bool importType(const frontend::SyntaxNode &specifier, const ModuleScope &from,
                    const std::string &name, const std::string &alias);
    void importValue(const frontend::SyntaxNode &specifier, const ModuleScope &from,
                     const std::string &name, const std::string &alias);
    // `inherited`: the type parameters of the class of a `static` function
    std::unique_ptr<FunctionInfo>
    resolveSignature(const frontend::SyntaxNode &node,
                     const std::vector<TypeParameterInfo *> &inherited = {});
    // False (reported): `overloads` already has a function these arguments would pick.
    bool fitsOverloads(const FunctionInfo &info, const std::vector<FunctionInfo *> &overloads,
                       const frontend::SyntaxNode &node);
    ModuleValueInfo &createModuleValue(const frontend::SyntaxNode &declarator,
                                       const std::string &name, bool isConst);
    // StaticDeclarations.cpp
    void declareStaticMembers(const frontend::SyntaxNode &node);
    void declareStaticFunction(StructInfo &info, const frontend::SyntaxNode &member,
                               const std::string &access);
    void declareStaticConst(StructInfo &info, const frontend::SyntaxNode &declarator,
                            const std::string &access);
    void registerOverload(std::unique_ptr<FunctionInfo> info, const frontend::SyntaxNode &node);

    TypeResolver &types_;
    TypeDeclarer &declarer_;
    StandardLibrary &standard_;
    // ImportSpecifier nodes already handled (the type pass runs before the value pass)
    std::unordered_set<const frontend::SyntaxNode *> resolvedImports_;
};

} // namespace saqut::compiler
