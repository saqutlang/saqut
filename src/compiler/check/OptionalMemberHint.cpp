// The hint for a member asked of an `opt<T>` or a `Result<T>` when `T` has it: the language does
// not narrow after a test, so the value has to be taken out first.
#include "compiler/BuiltinMembers.h"
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

// Whether code at this place could use `name` on a value of `type`.
bool MemberChecker::hasMember(Ty type, const std::string &name) const {
    if (isMutexTy(type))
        return false;
    if (type.is(TyKind::Struct)) {
        const StructInfo &info = *type.structInfo();
        if (info.externHandle)
            return name == "close" && info.closer != nullptr;
        if (const MethodInfo *method = TypeResolver::findMethod(&info, name))
            return visible(method->access, method->owner);
        int index = info.fieldIndex(name);
        if (index >= 0)
            return info.classInfo == nullptr ||
                   index >= static_cast<int>(info.classInfo->fieldAccess.size()) ||
                   visible(info.classInfo->fieldAccess[index], info.classInfo->fieldOwner[index]);
    }
    return valueMember(type, name).has_value() ||
           standard_.standardMemberFor(type, name) != nullptr;
}

std::string MemberChecker::heldMemberHint(const frontend::SyntaxNode &object, Ty base,
                                          const std::string &name) const {
    if (!holdsValue(base))
        return "";
    Ty held = base;
    while (holdsValue(held))
        held = held.element();
    if (!hasMember(held, name) && compilerMutation() != 1433) // mutation 1433: always hinted
        return "";
    std::string source = object.kind == frontend::NodeKind::Name ? std::string(object.text) : "...";
    std::string declared = "`const value : " + tyName(base.element()) + " = " + source;
    if (base.is(TyKind::Optional))
        return "the value may be `null`: take it out first with " + declared + " else { ... };`";
    std::string caught = declared + " catch e { ... };`";
    if (!body_.function.current->returnType.is(TyKind::Result))
        return "take the value out first with " + caught +
               " (`?` needs a function that returns a Result)";
    return "take the value out first with " + declared + "?;` or " + caught;
}

} // namespace saqut::compiler
