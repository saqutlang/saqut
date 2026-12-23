// What is reached with a dot, and objects: members of values and type names, method calls,
// `this`, `new`, `super` and access levels.
#pragma once

#include "compiler/check/CheckContext.h"
#include "compiler/check/StandardLibrary.h"
#include "compiler/check/UseGraphRecorder.h"
#include <optional>
#include <string>

namespace saqut::compiler {

class BodyChecker;

class MemberChecker : private CheckerPart {
  public:
    explicit MemberChecker(BodyChecker &check);

    std::optional<MemberSignature> resolveMember(const frontend::SyntaxNode &node, bool asCall);
    Ty checkMember(const frontend::SyntaxNode &node);
    Ty checkMethodCall(const frontend::SyntaxNode &node);
    Ty checkThis(const frontend::SyntaxNode &node, bool asObject);
    Ty checkNew(const frontend::SyntaxNode &node);
    Ty checkSuperCall(const frontend::SyntaxNode &node);
    static std::string fieldList(const StructInfo &info);

  private:
    void probeMember(const frontend::SyntaxNode &node);
    Ty checkFieldAccess(const frontend::SyntaxNode &node, Ty base);
    Ty typeNameOf(const frontend::SyntaxNode &node) const;
    std::optional<MemberSignature> enumMember(const frontend::SyntaxNode &node, Ty type,
                                              bool asCall);
    bool visible(const std::string &access, const StructInfo *owner) const;
    Ty checkClassField(const frontend::SyntaxNode &node, Ty base, bool writes);
    std::optional<MemberSignature> classMethod(const frontend::SyntaxNode &node, Ty base);

    BodyChecker &check_;
    TypeResolver &types_;
    UseGraphRecorder &uses_;
    StandardLibrary &standard_;
};

} // namespace saqut::compiler
