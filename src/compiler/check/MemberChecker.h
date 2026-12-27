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
    StructInfo *genericClassNamed(const frontend::SyntaxNode &type);
    Ty checkSuperCall(const frontend::SyntaxNode &node);
    static std::string fieldList(const StructInfo &info);
    // `static` members (StaticAccess.cpp)
    StructInfo *classNamed(const frontend::SyntaxNode &node) const;
    static std::string staticMemberHint(const StructInfo *type, const std::string &name);
    void reportNoStaticMember(const frontend::SyntaxNode &node, StructInfo &type);
    std::optional<MemberSignature> staticValue(const frontend::SyntaxNode &node, StructInfo &type,
                                               bool asCall, bool writes);
    bool visible(const std::string &access, const StructInfo *owner) const;
    // the type of a value a method is called on
    Ty receiverType(const frontend::SyntaxNode &object);

  private:
    bool isExternName(const frontend::SyntaxNode &node);
    Ty checkStandardOverload(const frontend::SyntaxNode &node,
                             const std::vector<FunctionInfo *> &overloads);
    bool checkMemberArguments(const frontend::SyntaxNode &node, const MemberSignature &member);
    // A member found by name, before it is checked against how it is used. `decided`: `member`
    // is already the answer (nothing: reported).
    struct MemberLookup {
        std::optional<MemberSignature> member;
        std::string owner, available, similar; // for the "has no member" diagnostic
        std::string takeOut;                   // hint: the member is one of what an opt holds
        bool decided = false;
    };
    static MemberLookup found(std::optional<MemberSignature> member);
    MemberLookup typeMemberLookup(const frontend::SyntaxNode &node, Ty typeName,
                                  const std::string &name, bool asCall);
    MemberLookup valueMemberLookup(const frontend::SyntaxNode &node, const std::string &name,
                                   bool asCall, bool writes);
    std::optional<MemberSignature> acceptMember(const frontend::SyntaxNode &node,
                                                const std::string &name, MemberLookup lookup,
                                                bool asCall);
    void probeMember(const frontend::SyntaxNode &node);
    // OptionalMemberHint.cpp
    std::string heldMemberHint(const frontend::SyntaxNode &object, Ty base,
                               const std::string &name) const;
    bool hasMember(Ty type, const std::string &name) const;
    Ty checkFieldAccess(const frontend::SyntaxNode &node, Ty base);
    Ty typeNameOf(const frontend::SyntaxNode &node) const;
    std::optional<MemberSignature> enumMember(const frontend::SyntaxNode &node, Ty type,
                                              bool asCall);
    void checkConstructorAccess(const frontend::SyntaxNode &node, const StructInfo &type,
                                bool isSuper);
    Ty checkClassField(const frontend::SyntaxNode &node, Ty base, bool writes);
    std::optional<MemberSignature> classMethod(const frontend::SyntaxNode &node, Ty base);

    BodyChecker &check_;
    TypeResolver &types_;
    UseGraphRecorder &uses_;
    StandardLibrary &standard_;
};

} // namespace saqut::compiler
