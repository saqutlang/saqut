// `shared<T>` values (docs/ADR.md ADR-9/5). Freezing writes every object and string of the graph
// into one group: its count word becomes `sign bit | address of the group`. The group has the one
// atomic count of all references from outside the graph; at 0 the whole graph is released, cycles
// included.
#pragma once

#include "runtime/rt.h"

namespace saqut::rt {

// Freezes the graph of `root`, which this thread holds alone (rt_transfer_check passed). Values in
// it that are frozen already stay in their own group.
void freezeGraph(ObjHeader *root);

} // namespace saqut::rt
