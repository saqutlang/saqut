// Types: what a written type means, and the rules that only need types (assignability, subclasses,
// generic bindings, what may cross a thread boundary). Depends on the context alone.
#pragma once

#include "compiler/check/CheckContext.h"

#include <unordered_set>
#include <vector>

namespace saqut::compiler {

class TypeResolver : private CheckerPart {
  public:
    explicit TypeResolver(CheckContext &context) : CheckerPart(context) {}

    Ty resolveType(const frontend::SyntaxNode &typeNode);
    Ty resolveParameterType(const frontend::SyntaxNode &typeNode); // a function type is allowed
    Ty resolveGenericType(const frontend::SyntaxNode &typeNode);
    // K-121)
    Ty resolveChannelType(const frontend::SyntaxNode &typeNode);
    Ty resolveSyncType(const frontend::SyntaxNode &typeNode);
    Ty resolveSharedType(const frontend::SyntaxNode &typeNode);
    std::vector<TypeParameterInfo *> declareTypeParameters(const frontend::SyntaxNode *list);
    static const frontend::SyntaxNode *typeParameterList(const frontend::SyntaxNode &declaration);
    static bool satisfies(Ty type, TypeParameterInfo::Constraint constraint);
    static Ty selfType(StructInfo *info);
    std::string notSendableReason(Ty type, std::unordered_set<const void *> &visiting) const;
    bool requireSendable(const frontend::SyntaxNode &at, Ty type, const std::string &use);
    bool accepts(Ty target, Ty actual) const;
    // the hint of a value of the wrong type: `as`, or for a `Map` or a `Set` what gives an array
    static std::string conversionHint(Ty target, Ty actual, bool canPropagate);
    // how to open a `Result` that stands where its value is needed; "" if `actual` is none.
    // `?` is offered only where it compiles (`canPropagate`).
    static std::string resultHint(Ty target, Ty actual, bool canPropagate);
    Ty errorType() const;
    void unify(Ty parameter, Ty actual, const FunctionInfo &target, TypeBindings &bindings);
    static FunctionInfo boundSignature(const FunctionInfo &function, Ty owner);
    static bool isSubclassOf(const StructInfo *type, const StructInfo *base);
    // DECISIONS.md L-7.9 for a member of `owner` used in the body of class `from` (null: outside
    // every class). Fields, methods and constructors share it.
    static bool memberVisible(const std::string &access, const StructInfo *owner,
                              const StructInfo *from);
    static bool implementsInterface(const StructInfo *type, const StructInfo *interface);
    static MethodInfo *findMethod(const StructInfo *type, const std::string &name);
    static bool isClassSubtype(Ty target, Ty actual);
    static const char *constraintName(TypeParameterInfo::Constraint constraint);
    static std::string constraintReason(Ty type, TypeParameterInfo::Constraint constraint);

  private:
    Ty resolveArrayType(const frontend::SyntaxNode &typeNode);
    Ty resolveResultType(const frontend::SyntaxNode &typeNode);
    Ty resolveWeakType(const frontend::SyntaxNode &typeNode);
    Ty resolveOptionalType(const frontend::SyntaxNode &typeNode);
    void reportUnknownType(const frontend::SyntaxNode &typeNode);
    bool isTypeName(std::string_view name) const;
    Ty resolveNamedType(const frontend::SyntaxNode &typeNode);
};

} // namespace saqut::compiler
