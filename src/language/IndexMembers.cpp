// What the name after a `.` (or a field initializer) means: from the checker's call targets, and
// otherwise from the type of the object, so a call with wrong arguments still finds its method.
#include "compiler/BuiltinMembers.h"
#include "language/IndexWalker.h"
#include "support/CompilerMutation.h"

namespace saqut::language {

using compiler::TyKind;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

const SyntaxNode *enumMemberNode(const compiler::EnumInfo &info, std::string_view name) {
    if (info.node == nullptr) // the built-in `ErrorType` (K-169)
        return nullptr;
    for (const SyntaxNode *member : info.node->children)
        if (member->text == name)
            return member;
    return nullptr;
}

} // namespace

const SyntaxNode *IndexWalker::memberDeclaration(const SyntaxNode &node,
                                                 const SyntaxNode *call) const {
    const compiler::TypedProgram &program = checked_.program();
    if (call != nullptr) {
        auto target = program.callTargets.find(call);
        if (target != program.callTargets.end() && target->second->node != nullptr)
            return target->second->node;
    }
    if (auto function = program.memberFunctions.find(&node);
        function != program.memberFunctions.end())
        return function->second->node;
    if (auto value = program.valueReads.find(&node); value != program.valueReads.end())
        return value->second->node; // a `static const`
    const SyntaxNode &object = *node.children[0];
    // `Class.name` of a call the checker refused
    if (object.kind == NodeKind::Name && program.record.localUses.count(&object) == 0)
        if (auto found = module_->structs.find(std::string(object.text));
            found != module_->structs.end() && found->second->classInfo != nullptr) {
            const compiler::ClassInfo &details = *found->second->classInfo;
            std::string name(node.text);
            if (auto functions = details.staticFunctions.find(name);
                functions != details.staticFunctions.end() && !functions->second.empty())
                return functions->second.front()->node;
            if (auto member = details.staticValues.find(name); member != details.staticValues.end())
                return member->second->node;
        }
    if (object.kind == NodeKind::Name && program.record.localUses.count(&object) == 0)
        if (auto found = module_->enums.find(std::string(object.text));
            found != module_->enums.end())
            return enumMemberNode(*found->second, node.text);
    auto type = program.types.find(&object);
    const compiler::StructInfo *structure = nullptr;
    compiler::Ty subject =
        type != program.types.end() ? type->second : compiler::Ty(compiler::Ty::Error);
    // a member of what an opt or a Result holds, as in the completion list; mutation 1433: not
    // looked into
    while (compiler::holdsValue(subject) && compilerMutation() != 1432)
        subject = subject.element();
    if (subject.is(TyKind::Struct))
        structure = subject.structInfo();
    else if (object.kind == NodeKind::This)
        structure = class_;
    // a mutex has no members (MemberChecker); mutation 1120: hover shows its std method
    if (structure == nullptr ||
        (compiler::isMutexTy(subject) && structure != class_ && compilerMutation() != 1120))
        return nullptr;
    if (const compiler::MethodInfo *method = findClassMethod(structure, node.text))
        return method->node;
    int field = structure->fieldIndex(std::string(node.text));
    return field < 0 ? nullptr : structure->fields[field].node;
}

void IndexWalker::member(const SyntaxNode &node, const SyntaxNode *call) {
    const SyntaxNode *declaration = memberDeclaration(node, call);
    // no declaration: only the built-in members the checker accepted, and the fields of the
    // built-in Error, are names of something
    if (declaration != nullptr || checked_.program().builtinMembers.count(&node) != 0 ||
        checked_.program().fieldIndices.count(&node) != 0)
        add(node, declaration, call);
}

void IndexWalker::structLiteral(const SyntaxNode &node) {
    auto type = checked_.program().types.find(&node);
    if (type == checked_.program().types.end() || !type->second.is(TyKind::Struct))
        return;
    const compiler::StructInfo &info = *type->second.structInfo();
    for (const SyntaxNode *initializer : node.children) {
        int field = info.fieldIndex(std::string(initializer->text));
        if (field >= 0 && info.fields[field].node != nullptr)
            add(*initializer, info.fields[field].node);
    }
}

const SyntaxNode *IndexWalker::constructorOf(const SyntaxNode *call) const {
    if (call == nullptr || call->kind != NodeKind::New)
        return nullptr;
    auto found = checked_.program().constructorCalls.find(call);
    if (found == checked_.program().constructorCalls.end() || found->second->classInfo == nullptr ||
        found->second->classInfo->constructor == nullptr)
        return nullptr;
    return found->second->classInfo->constructor->node;
}

} // namespace saqut::language
