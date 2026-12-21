// Cycle analysis over the HeavyIR type graph (docs/ADR.md ADR-1, ADR-5; DECISIONS.md K-93).
// A concrete heap type (an obj definition or an array type) "may cycle" when a chain of fields /
// elements, following every concrete type a value may hold, leads back to it. Only releases of
// such types register a cycle-collector candidate; acyclic programs pay nothing.
// A type counts only when its strongly connected component holds a MUTABLE edge (see CycleAnalysis.cpp).
#pragma once

#include "heavyir/HIR.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace saqut::hir {

class CycleAnalysis {
  public:
    explicit CycleAnalysis(const Module &module);

    // `concrete`: the type of a heap object (obj or array). Strings and everything else: false.
    bool mayCycle(const Type *concrete) const;
    // `staticType`: the type of a released value. True when any concrete type assignable to it
    // may cycle (subtypes of an obj, every type carrying an anyobj's table, opt of those).
    bool needsCandidate(const Type *staticType) const;
    // One "may_cycle <type>: yes|no" line per concrete obj and array type (--dump-hir tests).
    std::string dump() const;

  private:
    // `mutableEdge`: the edge may be created or replaced after its owner exists (field_set, array write).
    struct Edge {
        int target;
        bool mutableEdge;
    };
    struct Node {
        const Type *type;
        std::vector<Edge> edges;
        bool onCycle = false;
        int component = -1;
        int index = -1, lowLink = -1;
        bool onStack = false;
    };

    int nodeOf(const Type *concrete);
    void collectFieldWrites();
    bool fieldIsWritten(const TypeDef *owner, int fieldIndex) const;
    void addTargets(const Type *staticType, bool mutableEdge, std::vector<Edge> &out);
    void findComponents();
    void markCyclicComponents();
    void visit(int node);

    const Module &module_;
    std::vector<Node> nodes_;
    std::unordered_map<const Type *, int> ids_;
    // (type, field index) pairs that some field_set in the module writes
    std::vector<std::pair<const TypeDef *, int>> fieldWrites_;
    std::vector<int> stack_;
    int counter_ = 0;
    int componentCount_ = 0;
};

} // namespace saqut::hir
