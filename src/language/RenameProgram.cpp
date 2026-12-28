// See RenameProgram.h.
#include "language/RenameProgram.h"

#include "compiler/ProgramInfo.h"
#include "driver/StandardLibrary.h"
#include "language/Uri.h"

#include <algorithm>
#include <filesystem>

namespace saqut::language {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

bool isTypeNode(const SyntaxNode &node) {
    return node.kind == NodeKind::Class || node.kind == NodeKind::Struct ||
           node.kind == NodeKind::Interface || node.kind == NodeKind::Enum;
}

bool isConstructorNode(const SyntaxNode &node) {
    return node.kind == NodeKind::Method && !node.children.empty() &&
           node.children[0]->kind == NodeKind::Missing;
}

// The type and everything it extends or implements.
void ancestors(const compiler::StructInfo *type, std::vector<const compiler::StructInfo *> &into) {
    if (type == nullptr || std::find(into.begin(), into.end(), type) != into.end())
        return;
    into.push_back(type);
    if (type->classInfo == nullptr)
        return;
    ancestors(type->classInfo->base, into);
    for (const compiler::StructInfo *interface : type->classInfo->interfaces)
        ancestors(interface, into);
}

// A static member and a private method are no part of what a type inherits.
bool staysInItsType(const compiler::StructInfo &type, const SyntaxNode &member,
                    const std::string &name) {
    if (type.classInfo == nullptr || type.classInfo->isInterface)
        return false;
    if (type.classInfo->staticFunctions.count(name) != 0 ||
        type.classInfo->staticValues.count(name) != 0)
        return true;
    for (const auto &method : type.classInfo->methods)
        if (method->node == &member)
            return method->access == "private" && !method->isVirtual;
    return false;
}

// Every declared type of the program.
std::vector<const compiler::StructInfo *> typesOf(const compiler::CheckedProgram &checked) {
    std::vector<const compiler::StructInfo *> types;
    for (const auto &module : checked.program().modules)
        if (!module->isStandard)
            for (const auto &[name, type] : module->structs)
                types.push_back(type);
    return types;
}

} // namespace

RenameProgram::RenameProgram(const Analysis &analysis) : analysis_(analysis) {
    QueryTypes types(analysis.checked());
    occurrences_ = buildIndex(analysis.checked());
    const auto &modules = analysis.checked().sources().modules;
    for (const auto &module : modules)
        if (!module.isStandard)
            collect(*module.unit);
    for (const Occurrence &occurrence : occurrences_)
        if (occurrence.isDeclaration && !isStandard(occurrence.name.file))
            nodes_[{keyOf(occurrence.name.file), occurrence.name.begin}] = occurrence.declaration;
}

void RenameProgram::collect(const SyntaxNode &unit) {
    for (const SyntaxNode *item : unit.children) {
        if (item->kind == NodeKind::Const || item->kind == NodeKind::Let) {
            topLevel_.insert(item->children.begin(), item->children.end());
            continue;
        }
        if (item->kind == NodeKind::ExternBlock) {
            for (const SyntaxNode *child : item->children) {
                topLevel_.insert(child);
                if (child->kind == NodeKind::Function)
                    extern_.insert(child);
            }
            continue;
        }
        topLevel_.insert(item);
        if (isTypeNode(*item))
            collectMembers(*item);
    }
}

void RenameProgram::collectMembers(const SyntaxNode &type) {
    std::vector<const SyntaxNode *> pending(type.children.begin(), type.children.end());
    while (!pending.empty()) {
        const SyntaxNode *child = pending.back();
        pending.pop_back();
        if (child->kind == NodeKind::MemberGroup || child->kind == NodeKind::Const) {
            pending.insert(pending.end(), child->children.begin(), child->children.end());
            continue;
        }
        if (isConstructorNode(*child))
            constructors_[child] = &type;
        else if (child->kind != NodeKind::TypeParameters)
            owners_[child] = &type;
    }
}

std::string RenameProgram::keyOf(uint32_t file) const {
    const std::string &name = analysis_.checked().sources().fileById(file)->name();
    return isStandard(file) ? name : canonicalPath(name);
}

bool RenameProgram::isStandard(uint32_t file) const {
    const compiler::SourceModule &module = analysis_.checked().sources().modules[file];
    std::string stem = std::filesystem::path(module.file->name()).stem().string();
    return module.isStandard && module.file->name() == driver::standardFileName(stem);
}

bool RenameProgram::covers(const std::string &key) const {
    const auto &files = analysis_.checked().sources().files;
    for (uint32_t id = 0; id < files.size(); ++id)
        if (keyOf(id) == key)
            return true;
    return false;
}

const SyntaxNode *RenameProgram::entity(const SyntaxNode *declaration) const {
    auto found = constructors_.find(declaration);
    return found == constructors_.end() ? declaration : found->second;
}

DeclarationKey RenameProgram::declarationKey(const SyntaxNode &node) const {
    frontend::SourceSpan span;
    if (!nameSpanOf(analysis_.checked(), node, span))
        return {};
    return {keyOf(span.file), span.begin};
}

const SyntaxNode *RenameProgram::nodeAt(const DeclarationKey &key) const {
    auto found = nodes_.find(key);
    return found == nodes_.end() ? nullptr : found->second;
}

RenameKind RenameProgram::kindOf(const SyntaxNode &node) const {
    if (owners_.count(&node) != 0)
        return RenameKind::Member;
    return topLevel_.count(&node) != 0 ? RenameKind::Top : RenameKind::Local;
}

bool RenameProgram::isExtern(const SyntaxNode &node) const { return extern_.count(&node) != 0; }

void RenameProgram::growFamily(std::set<DeclarationKey> &seeds, const std::string &name) const {
    // the overloads: one import brings them all
    for (const DeclarationKey &seed : std::set<DeclarationKey>(seeds)) {
        const SyntaxNode *node = nodeAt(seed);
        if (node == nullptr || node->kind != NodeKind::Function || kindOf(*node) != RenameKind::Top)
            continue;
        for (const SyntaxNode *other : topLevel_)
            if (other->kind == NodeKind::Function && other->text == name &&
                other->span.file == node->span.file)
                seeds.insert(declarationKey(*other));
    }
    // Members of one type, and of a type and what it inherits from, share the name. A private or
    // static member stays within its own type.
    for (const compiler::StructInfo *type : typesOf(analysis_.checked())) {
        std::vector<const compiler::StructInfo *> line;
        ancestors(type, line);
        std::set<DeclarationKey> linked, own;
        bool hit = false, ownHit = false;
        for (const compiler::StructInfo *step : line)
            for (const auto &[member, owner] : owners_) {
                if (owner != step->node || member->text != name)
                    continue;
                DeclarationKey key = declarationKey(*member);
                bool local = staysInItsType(*step, *member, name);
                if (step == type) {
                    own.insert(key);
                    ownHit = ownHit || seeds.count(key) != 0;
                }
                if (!local) {
                    linked.insert(key);
                    hit = hit || seeds.count(key) != 0;
                }
            }
        if (hit)
            seeds.insert(linked.begin(), linked.end());
        if (ownHit)
            seeds.insert(own.begin(), own.end());
    }
}

bool RenameProgram::isTaken(const std::set<DeclarationKey> &seeds,
                            const std::set<std::string> &edited, const std::string &name) const {
    std::set<const SyntaxNode *> ownerNodes;
    bool top = false;
    for (const DeclarationKey &seed : seeds) {
        const SyntaxNode *node = nodeAt(seed);
        if (node == nullptr)
            continue;
        if (auto owner = owners_.find(node); owner != owners_.end())
            ownerNodes.insert(owner->second);
        else
            top = top || kindOf(*node) == RenameKind::Top;
    }
    auto declares = [&](const SyntaxNode *type) {
        for (const auto &[member, owner] : owners_)
            if (owner == type && member->text == name)
                return true;
        return false;
    };
    for (const SyntaxNode *type : ownerNodes)
        if (declares(type))
            return true;
    for (const compiler::StructInfo *type : typesOf(analysis_.checked())) {
        std::vector<const compiler::StructInfo *> line;
        ancestors(type, line);
        bool related = false, taken = false;
        for (const compiler::StructInfo *step : line) {
            related = related || ownerNodes.count(step->node) != 0;
            taken = taken || declares(step->node);
        }
        if (related && taken)
            return true;
    }
    if (!top)
        return false;
    for (const auto &module : analysis_.checked().program().modules) {
        if (module->isStandard || edited.count(canonicalPath(module->file->name())) == 0)
            continue;
        if (module->functions.count(name) != 0 || module->values.count(name) != 0 ||
            module->structs.count(name) != 0 || module->enums.count(name) != 0)
            return true;
    }
    return false;
}

} // namespace saqut::language
