// The names of the values and blocks of one function, unique and stable in the order they are
// asked.
#pragma once

#include "heavyir/HIR.h"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace saqut::hir::printing {

class ValueNames {
  public:
    // a constant is written as its literal
    std::string name(const Value *v);
    std::string typed(const Value *v) { return v->type->str() + " " + name(v); }
    std::string block(const Block *b);
    // the first block is always called "entry"
    void reserveEntry(const Block *entry);

  private:
    std::unordered_map<const Value *, std::string> names_;
    std::unordered_set<std::string> used_, usedVariables_;
    unsigned next_ = 0, vnext_ = 0;
    std::unordered_map<const Block *, std::string> blockNames_;
    std::unordered_set<std::string> usedBlockNames_;
};

} // namespace saqut::hir::printing
