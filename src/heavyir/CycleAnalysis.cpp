#include "heavyir/CycleAnalysis.h"

#include "compiler/CompilerMutation.h"

#include <algorithm>

namespace saqut::hir {

namespace {

// Concrete obj types a value of static type `def` may hold: the type and every type that has it as a prefix.
bool assignableObj(const TypeDef &actual, const TypeDef *declared) {
    if (compiler::compilerMutation() == 150) // mutation 150: only the declared type, never its subtypes
        return &actual == declared;
    return actual.hasPrefix(declared);
}

} // namespace

int CycleAnalysis::nodeOf(const Type *concrete) {
    auto it = ids_.find(concrete);
    if (it != ids_.end())
        return it->second;
    int id = (int)nodes_.size();
    ids_[concrete] = id;
    nodes_.push_back({concrete, {}});
    return id;
}

// Appends the nodes a value of `staticType` may point to. A weak box gives no edge: its target is not counted.
void CycleAnalysis::addTargets(const Type *staticType, std::vector<int> &out) {
    switch (staticType->kind) {
    case TypeKind::Obj:
        for (auto &def : module_.types.defs())
            if (def->isObj && !skipped(*def) && assignableObj(*def, staticType->def))
                out.push_back(nodeOf(def->type));
        break;
    case TypeKind::AnyObj:
        for (auto &def : module_.types.defs())
            if (def->isObj && !skipped(*def) && def->tableIndex(staticType->table) >= 0)
                out.push_back(nodeOf(def->type));
        break;
    case TypeKind::Array:
        out.push_back(nodeOf(staticType));
        break;
    case TypeKind::Opt:
        addTargets(staticType->elem, out);
        break;
    case TypeKind::Struct: // embedded value struct: its references count as the owner's
        for (auto &field : staticType->def->fields)
            addTargets(field.type, out);
        break;
    default:
        break;
    }
}

bool CycleAnalysis::skipped(const TypeDef &def) const {
    if (compiler::compilerMutation() == 160) // mutation 160: the acyclic qualifier is ignored
        return false;
    return honorAcyclic_ && def.acyclic;
}

CycleAnalysis::CycleAnalysis(const Module &module, bool honorAcyclic)
    : module_(module), honorAcyclic_(honorAcyclic) {
    for (auto &def : module.types.defs())
        if (def->isObj && !skipped(*def))
            nodeOf(def->type);
    // nodes_ grows while edges are built (arrays are found through fields); index, not iterator
    for (size_t i = 0; i < nodes_.size(); ++i) {
        const Type *type = nodes_[i].type;
        std::vector<int> targets;
        if (type->isObj())
            for (auto &field : type->def->fields)
                addTargets(field.type, targets);
        else if (compiler::compilerMutation() != 151) // mutation 151: array elements give no edge
            addTargets(type->elem, targets);
        std::sort(targets.begin(), targets.end());
        targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
        nodes_[i].edges = std::move(targets);
    }
    findComponents();
}

// Tarjan: a node is on a cycle when its component has more than one node or it has an edge to itself.
void CycleAnalysis::findComponents() {
    for (int i = 0; i < (int)nodes_.size(); ++i)
        if (nodes_[i].index < 0)
            visit(i);
}

void CycleAnalysis::visit(int node) {
    nodes_[node].index = nodes_[node].lowLink = counter_++;
    stack_.push_back(node);
    nodes_[node].onStack = true;
    for (int next : nodes_[node].edges) {
        if (next == node)
            nodes_[node].onCycle = true;
        if (nodes_[next].index < 0) {
            visit(next);
            nodes_[node].lowLink = std::min(nodes_[node].lowLink, nodes_[next].lowLink);
        } else if (nodes_[next].onStack) {
            nodes_[node].lowLink = std::min(nodes_[node].lowLink, nodes_[next].index);
        }
    }
    if (nodes_[node].lowLink != nodes_[node].index)
        return;
    std::vector<int> component;
    int member;
    do {
        member = stack_.back();
        stack_.pop_back();
        nodes_[member].onStack = false;
        component.push_back(member);
    } while (member != node);
    if (component.size() > 1)
        for (int id : component)
            nodes_[id].onCycle = true;
}

bool CycleAnalysis::mayCycle(const Type *concrete) const {
    auto it = ids_.find(concrete);
    return it != ids_.end() && nodes_[it->second].onCycle;
}

bool CycleAnalysis::needsCandidate(const Type *staticType) const {
    switch (staticType->kind) {
    case TypeKind::Obj:
        for (auto &def : module_.types.defs())
            if (def->isObj && assignableObj(*def, staticType->def) && mayCycle(def->type))
                return true;
        return false;
    case TypeKind::AnyObj:
        for (auto &def : module_.types.defs())
            if (def->isObj && def->tableIndex(staticType->table) >= 0 && mayCycle(def->type))
                return true;
        return false;
    case TypeKind::Array:
        return mayCycle(staticType);
    case TypeKind::Opt:
        return needsCandidate(staticType->elem);
    default:
        return false;
    }
}

std::string CycleAnalysis::dump() const {
    std::string text;
    for (auto &node : nodes_)
        text += "may_cycle " + node.type->str() + ": " + (node.onCycle ? "yes" : "no") + "\n";
    for (auto &def : module_.types.defs())
        if (def->isObj && ids_.find(def->type) == ids_.end())
            text += "may_cycle " + def->type->str() + ": no\n"; // declared acyclic: not in the graph
    return text;
}

} // namespace saqut::hir
