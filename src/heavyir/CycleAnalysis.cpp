#include "heavyir/CycleAnalysis.h"

#include "compiler/CompilerMutation.h"

#include <algorithm>

namespace saqut::hir {

// Why only mutable edges can close a cycle (DECISIONS.md K-94, K-112, ADR-1):
// a reference cycle needs a last edge, and that edge is created by writing into an object that
// ALREADY exists. obj_new / struct_new only move field values INTO an object that does not exist
// yet; nothing can point at it before the instruction ends, so none of the values it receives can
// reach it. Such "construction edges" therefore cannot be the last edge of any cycle. A cycle made
// only of construction edges is impossible. A strongly connected component can hold a runtime cycle
// only if at least one of its edges can be written later: a field some field_set writes (for the
// field's owner type or any type that has it as a prefix), or an array element (arrays are always
// treated as writable, since array_push / array_set / array_fill may run anywhere, std included).
// The rule is conservative: a mutable edge anywhere in the component makes every member "may
// cycle"; it never calls a type acyclic that a program could close into a cycle.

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

// Whether any field_set in the module (std included) writes field `fieldIndex` of `owner`. A write
// through a prefix type P writes the same field of every type that has P as a prefix.
bool CycleAnalysis::fieldIsWritten(const TypeDef *owner, int fieldIndex) const {
    for (auto &[writtenType, writtenIndex] : fieldWrites_)
        if (writtenIndex == fieldIndex && owner->hasPrefix(writtenType))
            return true;
    return false;
}

void CycleAnalysis::collectFieldWrites() {
    int mutation = compiler::compilerMutation();
    if (mutation == 170) // mutation 170: no field_set counts as a write (every field edge is construction)
        return;
    for (auto &function : module_.functions()) {
        for (auto &block : function->blocks)
            for (auto &inst : block->insts) {
                if (inst->op != Op::FieldSet || !inst->aux->isObj())
                    continue;
                // mutation 172: only the entry file (#1) is scanned; field_set in imported modules is missed
                if (mutation == 172 && inst->loc.valid() && inst->loc.file != 1)
                    continue;
                fieldWrites_.emplace_back(inst->aux->def, inst->field);
            }
    }
}

// Appends the edges a value of `staticType` may give. A weak box gives no edge: its target is not counted.
void CycleAnalysis::addTargets(const Type *staticType, bool mutableEdge, std::vector<Edge> &out) {
    switch (staticType->kind) {
    case TypeKind::Obj:
        for (auto &def : module_.types.defs())
            if (def->isObj && assignableObj(*def, staticType->def))
                out.push_back({nodeOf(def->type), mutableEdge});
        break;
    case TypeKind::AnyObj:
        for (auto &def : module_.types.defs())
            if (def->isObj && def->tableIndex(staticType->table) >= 0)
                out.push_back({nodeOf(def->type), mutableEdge});
        break;
    case TypeKind::Array:
        out.push_back({nodeOf(staticType), mutableEdge});
        break;
    case TypeKind::Opt:
        addTargets(staticType->elem, mutableEdge, out);
        break;
    case TypeKind::Struct: // embedded value struct: its references count as the owner's
        for (auto &field : staticType->def->fields)
            addTargets(field.type, mutableEdge, out);
        break;
    default:
        break;
    }
}

CycleAnalysis::CycleAnalysis(const Module &module) : module_(module) {
    collectFieldWrites();
    for (auto &def : module.types.defs())
        if (def->isObj)
            nodeOf(def->type);
    // nodes_ grows while edges are built (arrays are found through fields); index, not iterator
    for (size_t i = 0; i < nodes_.size(); ++i) {
        const Type *type = nodes_[i].type;
        std::vector<Edge> targets;
        if (type->isObj()) {
            for (size_t f = 0; f < type->def->fields.size(); ++f)
                addTargets(type->def->fields[f].type, fieldIsWritten(type->def, (int)f), targets);
        } else if (compiler::compilerMutation() != 151) { // mutation 151: array elements give no edge
            // mutation 171: array element edges count as construction edges
            addTargets(type->elem, compiler::compilerMutation() != 171, targets);
        }
        std::sort(targets.begin(), targets.end(), [](const Edge &a, const Edge &b) {
            return a.target != b.target ? a.target < b.target : a.mutableEdge > b.mutableEdge;
        });
        targets.erase(std::unique(targets.begin(), targets.end(),
                                  [](const Edge &a, const Edge &b) { return a.target == b.target; }),
                      targets.end());
        nodes_[i].edges = std::move(targets);
    }
    findComponents();
    markCyclicComponents();
}

// Tarjan assigns every node a component; markCyclicComponents then applies the mutable-edge rule.
void CycleAnalysis::findComponents() {
    for (int i = 0; i < (int)nodes_.size(); ++i)
        if (nodes_[i].index < 0)
            visit(i);
}

void CycleAnalysis::visit(int node) {
    nodes_[node].index = nodes_[node].lowLink = counter_++;
    stack_.push_back(node);
    nodes_[node].onStack = true;
    for (const Edge &edge : nodes_[node].edges) {
        int next = edge.target;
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
    for (int id : component)
        nodes_[id].component = componentCount_;
    ++componentCount_;
}

// A component is cyclic when one of its mutable edges stays inside it (a self edge included).
void CycleAnalysis::markCyclicComponents() {
    std::vector<bool> cyclic(componentCount_, false);
    for (auto &node : nodes_)
        for (const Edge &edge : node.edges)
            if (edge.mutableEdge && nodes_[edge.target].component == node.component)
                cyclic[node.component] = true;
    for (auto &node : nodes_)
        node.onCycle = cyclic[node.component];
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
    return text;
}

} // namespace saqut::hir
