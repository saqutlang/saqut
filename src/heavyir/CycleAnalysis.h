// Cycle analysis over the HeavyIR type graph (docs/ADR.md ADR-1, ADR-5; DECISIONS.md K-93).
// A concrete heap type (an obj definition or an array type) "may cycle" when a chain of fields /
// elements, following every concrete type a value may hold, leads back to it. Only releases of
// such types register a cycle-collector candidate; acyclic programs pay nothing.
#pragma once

#include "heavyir/HIR.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::hir {

class CycleAnalysis {
  public:
    // honorAcyclic: types the program declared acyclic (TypeDef::acyclic) are left out of the type graph. Debug
    // runs pass false: every type is analysed and the runtime checks the declaration (K-109).
    CycleAnalysis(const Module &module, bool honorAcyclic);

    // `concrete`: the type of a heap object (obj or array). Strings and everything else: false.
    bool mayCycle(const Type *concrete) const;
    // `staticType`: the type of a released value. True when any concrete type assignable to it
    // may cycle (subtypes of an obj, every type carrying an anyobj's table, opt of those).
    bool needsCandidate(const Type *staticType) const;
    // One "may_cycle <type>: yes|no" line per concrete obj and array type (--dump-hir tests).
    std::string dump() const;

  private:
    struct Node {
        const Type *type;
        std::vector<int> edges;
        bool onCycle = false;
        int index = -1, lowLink = -1;
        bool onStack = false;
    };

    int nodeOf(const Type *concrete);
    void addTargets(const Type *staticType, std::vector<int> &out);
    void findComponents();
    void visit(int node);

    bool skipped(const TypeDef &def) const;

    const Module &module_;
    bool honorAcyclic_;
    std::vector<Node> nodes_;
    std::unordered_map<const Type *, int> ids_;
    std::vector<int> stack_;
    int counter_ = 0;
};

} // namespace saqut::hir
