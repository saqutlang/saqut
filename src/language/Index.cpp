// Walks every tree and records the declarations and the uses of names; member names are resolved in
// IndexMembers.cpp.
#include "language/IndexWalker.h"
#include "support/CompilerMutation.h"

namespace saqut::language {

using frontend::NodeKind;
using frontend::SyntaxNode;

bool nameSpanOf(const compiler::CheckedProgram &checked, const SyntaxNode &node,
                frontend::SourceSpan &span) {
    const frontend::SourceFile *file = checked.sources().fileById(node.span.file);
    if (file == nullptr || node.text.empty())
        return false;
    const char *begin = file->text().data();
    if (node.text.data() < begin || node.text.data() + node.text.size() > begin + file->size())
        return false;
    size_t offset = static_cast<size_t>(node.text.data() - begin);
    span = {node.span.file, offset, offset + node.text.size()};
    return true;
}

bool isHiddenName(std::string_view name) { return name.substr(0, 2) == "__"; }

const compiler::MethodInfo *findClassMethod(const compiler::StructInfo *type,
                                            std::string_view name) {
    for (const compiler::StructInfo *current = type;
         current != nullptr && current->classInfo != nullptr; current = current->classInfo->base) {
        for (const auto &method : current->classInfo->methods)
            if (method->name == name)
                return method.get();
        for (const compiler::StructInfo *interface : current->classInfo->interfaces)
            if (const compiler::MethodInfo *found = findClassMethod(interface, name))
                return found;
    }
    return nullptr;
}

const Occurrence *occurrenceAt(const std::vector<Occurrence> &index, uint32_t file, size_t offset) {
    const Occurrence *touching = nullptr;
    for (const Occurrence &occurrence : index) {
        if (occurrence.name.file != file || offset < occurrence.name.begin ||
            offset > occurrence.name.end)
            continue;
        if (offset < occurrence.name.end)
            return &occurrence;
        if (compilerMutation() != 286) // mutation 286: not found right behind the name
            touching = &occurrence;
    }
    return touching;
}

void IndexWalker::add(const SyntaxNode &node, const SyntaxNode *declaration, const SyntaxNode *call,
                      const SyntaxNode *definition) {
    Occurrence occurrence;
    if (isHiddenName(node.text) || !nameSpanOf(checked_, node, occurrence.name))
        return;
    occurrence.declaration = declaration;
    occurrence.node = &node;
    occurrence.call = call;
    occurrence.definition = definition;
    occurrence.isDeclaration = declaration == &node;
    result_.push_back(occurrence);
}

const SyntaxNode *IndexWalker::typeDeclaration(std::string_view name) const {
    for (const SyntaxNode *parameter : typeParameters_)
        if (parameter->text == name)
            return parameter;
    if (auto found = module_->structs.find(std::string(name)); found != module_->structs.end())
        return found->second->node;
    if (auto found = module_->enums.find(std::string(name)); found != module_->enums.end())
        return found->second->node;
    return nullptr;
}

// The declaration a name of a module means (its own or an imported one).
const SyntaxNode *IndexWalker::moduleDeclaration(const compiler::ModuleScope &module,
                                                 std::string_view name) const {
    std::string key(name);
    if (auto found = module.functions.find(key);
        found != module.functions.end() && !found->second.empty())
        return found->second.front()->node;
    if (auto found = module.values.find(key); found != module.values.end())
        return found->second->node;
    if (auto found = module.structs.find(key); found != module.structs.end())
        return found->second->node;
    if (auto found = module.enums.find(key); found != module.enums.end())
        return found->second->node;
    return nullptr;
}

void IndexWalker::name(const SyntaxNode &node, const SyntaxNode *call) {
    const compiler::TypedProgram &program = checked_.program();
    if (auto local = program.record.localUses.find(&node);
        local != program.record.localUses.end()) {
        add(node, local->second, call);
        return;
    }
    if (auto value = program.valueReads.find(&node); value != program.valueReads.end()) {
        add(node, value->second->node, call);
        return;
    }
    if (call != nullptr) {
        auto target = program.callTargets.find(call);
        if (target != program.callTargets.end() && target->second->node != nullptr) {
            add(node, target->second->node, call);
            return;
        }
    }
    const SyntaxNode *declaration = moduleDeclaration(*module_, node.text);
    if (declaration != nullptr || node.text == "ErrorType" || // built in (K-169)
        (call != nullptr && (node.text == "print" || node.text == "weak" || node.text == "Error")))
        add(node, declaration, call);
}

void IndexWalker::import(const SyntaxNode &node) {
    auto target = module_->importTargets.find(&node);
    if (target == module_->importTargets.end())
        return;
    for (const SyntaxNode *specifier : node.children) {
        if (specifier->kind != NodeKind::ImportSpecifier)
            continue;
        const SyntaxNode *declaration = moduleDeclaration(*target->second, specifier->text);
        if (declaration == nullptr)
            continue;
        add(*specifier, declaration);
        for (const SyntaxNode *alias : specifier->children)
            add(*alias, declaration);
    }
}

// Names that declare something; true when the node's children are handled here.
void IndexWalker::declaration(const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Declarator:
    case NodeKind::Parameter:
    case NodeKind::Function:
    case NodeKind::Method:
    case NodeKind::Struct:
    case NodeKind::ExternHandle:
    case NodeKind::Class:
    case NodeKind::Interface:
    case NodeKind::Enum:
    case NodeKind::EnumMember:
    case NodeKind::Field:
    case NodeKind::TypeParameter:
    case NodeKind::ForEachStatement:
    case NodeKind::ForEachExpression:
    case NodeKind::ForEachValue:
    case NodeKind::Catch:
    case NodeKind::LockStatement:
        add(node, &node);
        break;
    default:
        break;
    }
}

void IndexWalker::enterDeclaration(const SyntaxNode &node) {
    if (node.kind == NodeKind::Class || node.kind == NodeKind::Struct ||
        node.kind == NodeKind::Interface) {
        auto found = module_->structs.find(std::string(node.text));
        class_ = found == module_->structs.end() ? nullptr : found->second;
    }
    for (const SyntaxNode *child : node.children)
        if (child->kind == NodeKind::TypeParameters)
            typeParameters_.insert(typeParameters_.end(), child->children.begin(),
                                   child->children.end());
}

void IndexWalker::walk(const SyntaxNode &node, const SyntaxNode *call) {
    size_t parameters = typeParameters_.size();
    compiler::StructInfo *outerClass = class_;
    enterDeclaration(node);
    declaration(node);
    switch (node.kind) {
    case NodeKind::Name:
        name(node, call);
        break;
    case NodeKind::NamedType:
        if (const SyntaxNode *type = typeDeclaration(node.text))
            add(node, type, nullptr, constructorOf(call));
        else if (node.text == "Error" || node.text == "ErrorType") // built in: a hover only
            add(node, nullptr);
        break;
    case NodeKind::Member:
        member(node, call);
        break;
    case NodeKind::This:
        if (class_ != nullptr)
            add(node, class_->node);
        break;
    case NodeKind::Super:
        if (class_ != nullptr && class_->classInfo != nullptr && class_->classInfo->base != nullptr)
            add(node, class_->classInfo->base->node);
        break;
    case NodeKind::StructLiteral:
        structLiteral(node);
        break;
    case NodeKind::Import:
        import(node);
        break;
    default:
        break;
    }
    children(node);
    typeParameters_.resize(parameters);
    class_ = outerClass;
}

void IndexWalker::children(const SyntaxNode &node) {
    if (node.kind == NodeKind::Import)
        return;
    for (size_t i = 0; i < node.children.size(); ++i) {
        const SyntaxNode *context = nullptr;
        if (i == 0 && (node.kind == NodeKind::Call || node.kind == NodeKind::New))
            context = &node;
        walk(*node.children[i], context);
    }
}

std::vector<Occurrence> IndexWalker::run() {
    for (const auto &module : checked_.program().modules) {
        module_ = module.get();
        walk(*module->unit, nullptr);
    }
    return std::move(result_);
}

std::vector<Occurrence> buildIndex(const compiler::CheckedProgram &checked) {
    return IndexWalker(checked).run();
}

} // namespace saqut::language
