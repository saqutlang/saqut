// What the rename needs to know about one checked program: every written name with the
// declaration it means, and where each declaration stands (member of which type, top level).
#pragma once

#include "language/Analysis.h"
#include "language/Index.h"

#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace saqut::language {

// A declaration across checks: its file and the offset of its name.
using DeclarationKey = std::pair<std::string, size_t>;

enum class RenameKind { Local, Top, Member };

class RenameProgram {
  public:
    explicit RenameProgram(const Analysis &analysis);

    const std::vector<Occurrence> &occurrences() const { return occurrences_; }
    // The files of this check, by canonical path; std files by their embedded name.
    std::string keyOf(uint32_t file) const;
    bool isStandard(uint32_t file) const;
    bool covers(const std::string &key) const;
    // A constructor is its class.
    const frontend::SyntaxNode *entity(const frontend::SyntaxNode *declaration) const;
    DeclarationKey declarationKey(const frontend::SyntaxNode &node) const;
    const frontend::SyntaxNode *nodeAt(const DeclarationKey &key) const;
    RenameKind kindOf(const frontend::SyntaxNode &node) const;
    bool isExtern(const frontend::SyntaxNode &node) const;

    // Adds the declarations that must keep one name with those in `seeds`: the overloads of a
    // function, and the members that override or implement one another.
    void growFamily(std::set<DeclarationKey> &seeds, const std::string &name) const;
    // Whether `name` is already taken where `seeds` are declared or used (`edited`: the files the
    // rename writes).
    bool isTaken(const std::set<DeclarationKey> &seeds, const std::set<std::string> &edited,
                 const std::string &name) const;

  private:
    void collect(const frontend::SyntaxNode &unit);
    void collectMembers(const frontend::SyntaxNode &type);

    const Analysis &analysis_;
    std::vector<Occurrence> occurrences_;
    std::unordered_map<const frontend::SyntaxNode *, const frontend::SyntaxNode *> owners_;
    std::unordered_map<const frontend::SyntaxNode *, const frontend::SyntaxNode *> constructors_;
    std::set<const frontend::SyntaxNode *> topLevel_;
    std::set<const frontend::SyntaxNode *> extern_;
    std::map<DeclarationKey, const frontend::SyntaxNode *> nodes_;
};

} // namespace saqut::language
