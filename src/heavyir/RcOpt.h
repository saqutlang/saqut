// HeavyIR RC optimization pass (rc-opt). LLVM sees counter operations as ordinary load/store and
// does not know their ownership meaning; so retain/release pairs are eliminated in HeavyIR, while
// the meaning is still known (like Swift's ARC opt in SIL).
//
// CONSERVATIVE: only two rules, only within the same block, only within a function:
//  A) adjacent pair:  retain T x ; release T x                       -> both are deleted
//  B) safe interval:  retain T x ; <safe instructions> ; release T x  -> both are deleted
//     safe instructions: arithmetic (add/sub/mul/div/rem/neg + *_wrap), comparison (eq..ge),
//     field_get, array_get, array_len, string_len, string_get, array_get_unchecked, string_get_unchecked,
//     copy, opt_is. If x is a $variable,
//     an instruction writing to it (dest) in the interval is not safe. If the interval contains a
//     call, call_indirect, a release (of any value), a retain, field_set, array_set, array_push,
//     init, a terminator or any other instruction, the pair is NOT deleted.
//  C) move at the last use: retain A ; <neutral instructions> ; release V, where A is V or an alias
//     of it (opt_unwrap/opt_some/copy: the same pointer), A has at most one moving use (array_push,
//     field_set, obj_new/struct_new field, init, ret ...) and V is read or written nowhere between
//     the two and never again afterwards -> both are deleted; the count V held travels with A's
//     move. One extension of "same block": a release that sits at the start of EVERY successor
//     block (each reached only from the retain's block) counts, when A has a moving use (src/heavyir/RcOptMove.cpp).
// NO other cross-block and NO cross-function optimization. Details: docs/heavyir-lowering.md "rc-opt".
#pragma once

#include "heavyir/HIR.h"

namespace saqut::hir {

struct RcOptStats {
    unsigned adjacent = 0; // number of pairs deleted by rule A
    unsigned interval = 0; // number of pairs deleted by rule B
    unsigned moved = 0;    // number of pairs deleted by rule C (move at the last use)
    unsigned pairs() const { return adjacent + interval + moved; }
};

// Modifies the module in place (deletes retain/release instructions). The module must be verified;
// the output stays verified too.
RcOptStats rcOpt(Module &m);

} // namespace saqut::hir
