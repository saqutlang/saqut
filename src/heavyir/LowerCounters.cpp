#include "heavyir/LowerCounters.h"
#include "runtime/Experiment.h"
#include "runtime/cycles.h"
#include "runtime/rt.h"

namespace saqut::hir::lowering {

namespace {

// A type as the program writes it, not as the compiler names it.
std::string sourceName(const Type *t) {
    // mutation 1169: the compiler's names reach the report
    if (compilerMutation() == 1169)
        return t->str();
    switch (t->kind) {
    case TypeKind::Int:
        if (t->bits == 8)
            return "byte";
        if (t->bits == 32)
            return t->isSigned ? "int" : "uint";
        return t->isSigned ? "long" : "ulong";
    case TypeKind::Float:
        return "double";
    case TypeKind::Dec:
        return "decimal";
    case TypeKind::Array:
        return sourceName(t->elem) + "[]";
    case TypeKind::Opt:
        return "opt<" + sourceName(t->elem) + ">";
    case TypeKind::Obj:
    case TypeKind::Struct:
        if (!t->def->dbgName.empty())
            return t->def->dbgName;
        // the objects the compiler makes for itself
        return t->def->name.rfind("sqt.spawn.arguments.", 0) == 0 ? "spawn arguments"
                                                                  : "(compiler's own)";
    case TypeKind::AnyObj:
        return "(object of an interface)";
    case TypeKind::Fn:
    case TypeKind::Bound:
        return "function";
    default:
        return t->str();
    }
}

} // namespace

void Counters::note(L::Value *counting, char sign, const Type *t) {
    if (mark_)
        static_cast<L::Instruction *>(counting)->note = std::string(1, sign) + sourceName(t);
}

void Counters::retain(const Type *t, L::Value *x) {
    if (experiment::noRc())
        return; // T-0 NORC mode: no counter operations at all
    switch (t->kind) {
    case TypeKind::Obj:
        if (t->def->atomicRc) { // a handle: several threads count it
            note(b_.atomicRMW(L::RMWOp::Add, x, b_.i64(1), L::Ordering::Relaxed), '+', t);
            break;
        }
        [[fallthrough]];
    case TypeKind::Array:
    case TypeKind::AnyObj:
        retainObject(t, x);
        break;
    case TypeKind::String: // an immortal literal (rc < 0, read-only memory) is never written
        retainString(t, x);
        break;
    case TypeKind::Opt: {
        x = flow_.carry(x);
        flow_.when(b_.icmp(L::Pred::NE, x, b_.null()), "retain", [&] { retain(t->elem, x); });
        break;
    }
    case TypeKind::Struct: {
        x = flow_.carry(x);
        for (size_t i = 0; i < t->def->fields.size(); ++i)
            if (t->def->fields[i].type->hasRefs())
                retain(t->def->fields[i].type, b_.extractValue(x, {(unsigned)i}));
        break;
    }
    default:
        break;
    }
}

void Counters::retainObject(const Type *t, L::Value *x) {
    if (hm_.isShareable(t)) { // a frozen value is counted by its group (rc < 0)
        x = flow_.carry(x);
        auto *word = flow_.carry(b_.load(lt_.i64(), x, "rc"));
        flow_.when(b_.icmp(L::Pred::SLT, word, b_.i64(0)), "frozen",
                   [&] { note(b_.call(runtime_.rtFrozenRetain_, {x}), '+', t); });
        flow_.when(b_.icmp(L::Pred::SGE, word, b_.i64(0)), "retain", [&] {
            note(b_.store(b_.add(word, b_.i64(1)), x), '+', t);
            if (runtime_.rtExpRetain_)
                b_.call(runtime_.rtExpRetain_, {});
        });
        return;
    }
    auto *rc = b_.load(lt_.i64(), x, "rc");
    auto *grown = b_.add(rc, b_.i64(1));
    note(b_.store(grown, x), '+', t);
    if (runtime_.rtExpRetain_)
        b_.call(runtime_.rtExpRetain_, {});
}

void Counters::retainString(const Type *t, L::Value *x) {
    x = flow_.carry(x);
    auto *rc = b_.load(lt_.i64(), x, "rc");
    flow_.when(b_.icmp(L::Pred::SGE, rc, b_.i64(0)), "retain", [&] {
        auto *grown = b_.add(b_.load(lt_.i64(), x, "rc"), b_.i64(1));
        note(b_.store(grown, x), '+', t);
        if (runtime_.rtExpRetain_)
            b_.call(runtime_.rtExpRetain_, {});
    });
    if (!hm_.shareable.empty()) // a string of a frozen graph
        whenFrozenString(t, x, runtime_.rtFrozenRetain_, '+');
}

void Counters::releaseHandle(const Type *t, L::Value *x) {
    x = flow_.carry(x);
    auto *before = b_.atomicRMW(L::RMWOp::Sub, x, b_.i64(1), L::Ordering::AcqRel);
    note(before, '-', t);
    flow_.when(
        b_.icmp(L::Pred::EQ, before, b_.i64(1)), "destroy",
        [&] { b_.call(runtime_.rtHandleDestroy_, {x}); }, L::BranchHint::Unlikely);
}

void Counters::whenFrozenString(const Type *t, L::Value *x, L::Function *call, char sign) {
    auto *word = b_.load(lt_.i64(), x, "rc");
    flow_.when(b_.and_(b_.icmp(L::Pred::SLT, word, b_.i64(0)),
                       b_.icmp(L::Pred::NE, word, b_.i64(rt::RT_IMMORTAL))),
               "frozen", [&] { note(b_.call(call, {x}), sign, t); });
}

bool Counters::needsCandidate(const Type *t) {
    auto it = candidateCache_.find(t);
    if (compilerMutation() == 149 || rt::cyclesDisabled()) // mutation 149 / --cycles=none-exp
        return false;
    if (it == candidateCache_.end())
        it = candidateCache_.emplace(t, cycles_.needsCandidate(t)).first;
    return it->second;
}

void Counters::release(const Type *t, L::Value *x, const Var *stamp) {
    if (experiment::noRc())
        return; // T-0 NORC mode: nothing is released
    switch (t->kind) {
    case TypeKind::Obj:
        if (t->def->atomicRc) {
            if (compilerMutation() != 212) // mutation 212: a handle is never let go
                releaseHandle(t, x);
            break;
        }
        [[fallthrough]];
    case TypeKind::Array:
    case TypeKind::String:
    case TypeKind::AnyObj:
        releaseCounted(t, x, stamp);
        break;
    case TypeKind::Opt: {
        x = flow_.carry(x);
        flow_.when(b_.icmp(L::Pred::NE, x, b_.null()), "release",
                   [&] { release(t->elem, x, stamp); });
        break;
    }
    case TypeKind::Struct: {
        x = flow_.carry(x);
        for (size_t i = 0; i < t->def->fields.size(); ++i)
            if (t->def->fields[i].type->hasRefs())
                release(t->def->fields[i].type, b_.extractValue(x, {(unsigned)i}), stamp);
        break;
    }
    default:
        break;
    }
}

void Counters::releaseCounted(const Type *t, L::Value *x, const Var *stamp) {
    x = flow_.carry(x);
    if (t->isString()) { // an immortal literal (rc < 0, read-only memory) is never written
        auto *word = flow_.carry(b_.load(lt_.i64(), x, "rc"));
        flow_.when(b_.icmp(L::Pred::SGE, word, b_.i64(0)), "release",
                   [&] { decrement(t, x, stamp); });
        if (!hm_.shareable.empty()) // a string of a frozen graph
            flow_.when(b_.and_(b_.icmp(L::Pred::SLT, word, b_.i64(0)),
                               b_.icmp(L::Pred::NE, word, b_.i64(rt::RT_IMMORTAL))),
                       "frozen", [&] { note(b_.call(runtime_.rtFrozenRelease_, {x}), '-', t); });
    } else if (hm_.isShareable(t)) {
        auto *word = flow_.carry(b_.load(lt_.i64(), x, "rc"));
        flow_.when(b_.icmp(L::Pred::SGE, word, b_.i64(0)), "release",
                   [&] { decrement(t, x, stamp); });
        flow_.when(b_.icmp(L::Pred::SLT, word, b_.i64(0)), "frozen",
                   [&] { note(b_.call(runtime_.rtFrozenRelease_, {x}), '-', t); });
    } else {
        decrement(t, x, stamp);
    }
}

// The count goes down by one; then what follows from the new word
void Counters::decrement(const Type *t, L::Value *x, const Var *stamp) {
    auto *nrc = b_.sub(b_.load(lt_.i64(), x, "rc"), b_.i64(1));
    note(b_.store(nrc, x), '-', t);
    if (runtime_.rtExpRelease_)
        b_.call(runtime_.rtExpRelease_, {});
    // dead: obj/array go to the iterative drop queue; a string has no sub-objects,
    // freed directly dead: all heap kinds take the same path (the iterative drop queue)
    // only the count bits decide death: the flag bits (ADR-5) may be set on a live
    // count of 0
    auto *count = b_.and_(nrc, b_.i64(rt::RC_COUNT_MASK));
    if (compilerMutation() ==
        148) // mutation 148: death is tested on the whole word (flag bits count)
        count = nrc;
    L::Value *candidate = needsCandidate(t) ? cycleCandidate(nrc, count, stamp) : nullptr;
    flow_.when(b_.icmp(L::Pred::EQ, count, b_.i64(0)), "dead",
               [&] { b_.call(runtime_.rtDead_, {x}); });
    if (candidate)
        flow_.when(candidate, "candidate", [&] { b_.call(runtime_.rtCandidate_, {x}); });
}

// a live object of a type that may cycle: remember it as a possible cycle root (ADR-5)
L::Value *Counters::cycleCandidate(L::Value *nrc, L::Value *count, const Var *stamp) {
    // a live object of a type that may cycle: remember it as a possible cycle root
    // (ADR-5)
    auto *buffered = b_.and_(nrc, b_.i64(rt::RC_BUFFERED));
    auto *candidate =
        b_.and_(b_.icmp(L::Pred::NE, count, b_.i64(0)), b_.icmp(L::Pred::EQ, buffered, b_.i64(0)));
    if (stamp) // a temporary borrow undone in the same epoch is no candidate
               // (K-109)
        candidate =
            compilerMutation() == 163 // mutation 163: the epoch is not compared
                ? b_.icmp(L::Pred::NE, count, count)
                : b_.and_(candidate, b_.icmp(L::Pred::NE, isolate_.epoch(), values_.val(stamp)));
    return flow_.carry(candidate); // used after the dead branch splits the block
}

} // namespace saqut::hir::lowering
