// The tree walk behind buildIndex (Index.cpp, IndexMembers.cpp).
#pragma once

#include "language/Index.h"

namespace saqut::language {

class IndexWalker {
  public:
    explicit IndexWalker(const compiler::CheckedProgram &checked) : checked_(checked) {}
    std::vector<Occurrence> run();

  private:
    void walk(const frontend::SyntaxNode &node, const frontend::SyntaxNode *call);
    void children(const frontend::SyntaxNode &node);
    void enterDeclaration(const frontend::SyntaxNode &node);
    void declaration(const frontend::SyntaxNode &node);
    void add(const frontend::SyntaxNode &node, const frontend::SyntaxNode *declaration,
             const frontend::SyntaxNode *call = nullptr,
             const frontend::SyntaxNode *definition = nullptr);
    void name(const frontend::SyntaxNode &node, const frontend::SyntaxNode *call);
    void import(const frontend::SyntaxNode &node);
    const frontend::SyntaxNode *typeDeclaration(std::string_view name) const;
    const frontend::SyntaxNode *moduleDeclaration(const compiler::ModuleScope &module,
                                                  std::string_view name) const;
    // IndexMembers.cpp
    void member(const frontend::SyntaxNode &node, const frontend::SyntaxNode *call);
    void structLiteral(const frontend::SyntaxNode &node);
    const frontend::SyntaxNode *memberDeclaration(const frontend::SyntaxNode &node,
                                                  const frontend::SyntaxNode *call) const;
    const frontend::SyntaxNode *constructorOf(const frontend::SyntaxNode *call) const;

    const compiler::CheckedProgram &checked_;
    const compiler::ModuleScope *module_ = nullptr;
    compiler::StructInfo *class_ = nullptr;
    std::vector<const frontend::SyntaxNode *> typeParameters_;
    std::vector<Occurrence> result_;
};

} // namespace saqut::language
