// rc-opt rule C (docs/heavyir-lowering.md "rc-opt"): `retain A ... release V` where A is V or an
// alias of it (opt_unwrap / opt_some / copy keep the same pointer) is deleted when the count V
// holds can simply travel with A. Soundness: outside the interval both programs have the same
// counts; inside it the count is one lower, so the interval may hold nothing that could drop a
// count (release, call, array_pop ...) and V must not be read, written or read again afterwards
// (DECISIONS.md K-110). A has at most one moving use (array_push, field_set, obj_new/struct_new
// field, init, ret ...).
#include "heavyir/RcOptMove.h"

#include "heavyir/RcOptMutation.h"

#include <algorithm>
#include <unordered_set>

namespace saqut::hir {

namespace {

using ValueSet = std::unordered_set<const Value *>;

// Mutations (SAQUT_RCOPT_MUTATE, scripts/rcopt_mutation.sh): 6 = the interval may read or write V,
// 7 = the interval is not checked at all (calls, releases, pops ...), 8 = V may be read after the
// release, 9 = A may have more than one moving use, 10 = pairs of types that may cycle are moved even when the moving use is a heap write.
bool isAliasForming(const Instruction &instruction) {
    return !instruction.dest && !instruction.ops.empty() &&
           (instruction.op == Op::OptUnwrap || instruction.op == Op::OptSome ||
            instruction.op == Op::Copy);
}

// The value a chain of alias-forming instructions starts from.
const Value *rootOf(const Value *value) {
    while (value != nullptr && value->vkind == ValueKind::Inst) {
        auto *instruction = static_cast<const Instruction *>(value);
        if (!isAliasForming(*instruction))
            break;
        value = instruction->ops[0];
    }
    return value;
}

bool isTrackedRoot(const Value *root) { return root != nullptr && !root->isConstant(); }

// Does operand `index` of the instruction move its value (the count travels, nothing changes)?
bool movesOperand(const Instruction &instruction, size_t index) {
    switch (instruction.op) {
    case Op::ArrayPush:
    case Op::ArrayPushReserved:
    case Op::FieldSet:
    case Op::RefStore:
    case Op::Init:
        return index == 1;
    case Op::ArraySet:
    case Op::ArrayFill:
        return index == 2;
    case Op::GlobalStore:
    case Op::Ret:
        return index == 0;
    case Op::ObjNew:
    case Op::StructNew:
        return true;
    case Op::Call: // an owned parameter takes the count over
        return instruction.callee != nullptr && index < instruction.callee->params.size() &&
               instruction.callee->params[index]->owned;
    default:
        return false;
    }
}

// Instructions that cannot drop a count: nothing is released, called or freed.
bool neutralInside(const Instruction &instruction) {
    switch (instruction.op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::Div:
    case Op::Rem:
    case Op::Neg:
    case Op::AddWrap:
    case Op::SubWrap:
    case Op::MulWrap:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Not:
    case Op::Shl:
    case Op::Shr:
    case Op::Eq:
    case Op::Ne:
    case Op::Lt:
    case Op::Le:
    case Op::Gt:
    case Op::Ge:
    case Op::Conv:
    case Op::ConvWrap:
    case Op::FieldGet:
    case Op::ArrayGet:
    case Op::ArrayGetUnchecked:
    case Op::ArrayLen:
    case Op::StringLen:
    case Op::StringLetters:
    case Op::BytesFind:
    case Op::StringGet:
    case Op::StringGetUnchecked:
    case Op::Copy:
    case Op::OptIs:
    case Op::OptUnwrap:
    case Op::OptSome:
    case Op::OptNone:
    case Op::FieldSet:
    case Op::ArrayPush:
    case Op::ArrayPushReserved:
    case Op::ArraySet:
    case Op::ArrayFill:
    case Op::ObjNew:
    case Op::StructNew:
        return true;
    default:
        return false;
    }
}

// retain and release name the same pointer: the same type, or opt<T> against T.
bool sameKind(const Type *retained, const Type *released) {
    if (retained == released)
        return true;
    return (released->isOpt() && released->elem == retained) ||
           (retained->isOpt() && retained->elem == released);
}

bool addressTaken(const Function &function, const Value *variable) {
    for (auto &block : function.blocks)
        for (auto &instruction : block->insts)
            if (instruction->op == Op::VarRef && !instruction->ops.empty() &&
                instruction->ops[0] == variable)
                return true;
    return false;
}

std::vector<Block *> successorsOf(const Block &block) {
    std::vector<Block *> result;
    if (const Instruction *terminator = block.terminator())
        for (Block *target : terminator->blocks)
            if (std::find(result.begin(), result.end(), target) == result.end())
                result.push_back(target);
    return result;
}

bool onlyPredecessorIs(const Function &function, const Block *target, const Block *only) {
    for (auto &block : function.blocks)
        if (block.get() != only)
            for (Block *successor : successorsOf(*block))
                if (successor == target)
                    return false;
    return true;
}

// Is `root` (a $variable or a %parameter) read before it is written, on some path from `start`?
bool readsBeforeWrite(Block &block, size_t start, const Value *root,
                      std::unordered_set<Block *> &seen) {
    for (size_t k = start; k < block.insts.size(); ++k) {
        const Instruction &instruction = *block.insts[k];
        bool initialization = instruction.op == Op::Init;
        for (size_t o = initialization ? 1 : 0; o < instruction.ops.size(); ++o)
            if (instruction.ops[o] == root)
                return true;
        if (initialization && !instruction.ops.empty() && instruction.ops[0] == root)
            return false;
        if (instruction.dest == root)
            return false;
    }
    for (Block *successor : successorsOf(block))
        if (seen.insert(successor).second && readsBeforeWrite(*successor, 0, root, seen))
            return true;
    return false;
}

struct Pair {
    Function &function;
    const Value *root;
    ValueSet chain; // A and the values derived from it
    unsigned moves = 0;
    bool heapWrite = false; // the moving use stores into an existing heap object (K-110 correction)
};

// A store into an existing heap object (not ref_store: its target is a frame slot, which is a root and
// can never be part of a garbage cycle).
bool isHeapWrite(Op op) {
    return op == Op::FieldSet || op == Op::ArrayPush || op == Op::ArrayPushReserved ||
           op == Op::ArraySet || op == Op::ArrayFill;
}

// One instruction strictly between the retain and the release.
bool allowedInside(const Instruction &instruction, Pair &pair) {
    if (rcOptMutation() == 7)
        return true;
    if (!neutralInside(instruction))
        return false;
    if (rcOptMutation() == 6)
        return true;
    if (instruction.dest == pair.root)
        return false;
    for (size_t k = 0; k < instruction.ops.size(); ++k) {
        const Value *operand = instruction.ops[k];
        if (rootOf(operand) != pair.root)
            continue;
        bool inChain = pair.chain.count(operand) != 0;
        if (inChain && isAliasForming(instruction)) {
            pair.chain.insert(&instruction);
        } else if (inChain && movesOperand(instruction, k)) {
            if (++pair.moves > 1 && rcOptMutation() != 9)
                return false;
            pair.heapWrite = pair.heapWrite || isHeapWrite(instruction.op);
        } else {
            return false;
        }
    }
    return true;
}

// The rest of the block after the release: V is never used again (a moving use of a derived
// %temporary is the one exception) and no path of the function reads it before writing it.
bool lastUseAfter(Block &block, size_t release, Pair &pair, bool allowChain) {
    bool killed = false;
    for (size_t k = release + 1; k < block.insts.size() && !killed; ++k) {
        const Instruction &instruction = *block.insts[k];
        bool initialization = instruction.op == Op::Init;
        for (size_t o = initialization ? 1 : 0; o < instruction.ops.size(); ++o) {
            const Value *operand = instruction.ops[o];
            if (rootOf(operand) != pair.root || rcOptMutation() == 8)
                continue;
            bool isTemporary = operand->vkind == ValueKind::Inst;
            if (!allowChain || !isTemporary || pair.chain.count(operand) == 0)
                return false;
            if (isAliasForming(instruction)) {
                pair.chain.insert(&instruction);
            } else if (movesOperand(instruction, o)) {
                if (++pair.moves > 1 && rcOptMutation() != 9)
                    return false;
                pair.heapWrite = pair.heapWrite || isHeapWrite(instruction.op);
            } else {
                return false;
            }
        }
        killed = instruction.dest == pair.root ||
                 (initialization && !instruction.ops.empty() && instruction.ops[0] == pair.root);
    }
    if (killed || pair.root->vkind == ValueKind::Inst || rcOptMutation() == 8)
        return true;
    std::unordered_set<Block *> seen;
    for (Block *successor : successorsOf(block))
        if (seen.insert(successor).second && readsBeforeWrite(*successor, 0, pair.root, seen))
            return false;
    return true;
}

bool isReleaseOfRoot(const Instruction &instruction, const Pair &pair, const Type *retained) {
    return instruction.op == Op::Release && rootOf(instruction.ops[0]) == pair.root &&
           sameKind(retained, instruction.aux);
}

// The release is not in this block: every successor starts with it (after neutral instructions that
// do not touch V), each is reached only from this block, and A has a moving use. Returns the
// release of each successor, or empty when the shape does not match.
struct SuccessorRelease {
    Block *block;
    size_t index;
};

bool findSuccessorReleases(Block &block, Pair &pair, const Type *retained,
                           std::vector<SuccessorRelease> &found) {
    const Instruction *terminator = block.terminator();
    if (pair.moves != 1 || terminator == nullptr || terminator->blocks.empty() ||
        pair.root->vkind == ValueKind::Inst)
        return false;
    for (Block *successor : successorsOf(block)) {
        if (successor == &block || !onlyPredecessorIs(pair.function, successor, &block))
            return false;
        size_t k = 0;
        for (; k < successor->insts.size(); ++k) {
            const Instruction &instruction = *successor->insts[k];
            if (isReleaseOfRoot(instruction, pair, retained))
                break;
            Pair untouched{pair.function, pair.root, {}, 0};
            if (instruction.isTerminator() || !allowedInside(instruction, untouched))
                return false;
        }
        if (k == successor->insts.size())
            return false;
        Pair after{pair.function, pair.root, {}, 0};
        if (!lastUseAfter(*successor, k, after, false))
            return false;
        found.push_back({successor, k});
    }
    return !found.empty();
}

// Where the forward scan from a retain stopped.
enum class Stop { Release, Terminator, Blocked };

Stop scanForRelease(Block &block, size_t retainIndex, Pair &pair, size_t &release) {
    const Type *retained = block.insts[retainIndex]->aux;
    for (size_t k = retainIndex + 1; k < block.insts.size(); ++k) {
        const Instruction &instruction = *block.insts[k];
        if (isReleaseOfRoot(instruction, pair, retained)) {
            release = k;
            return Stop::Release;
        }
        if (instruction.isTerminator())
            return Stop::Terminator;
        if (!allowedInside(instruction, pair))
            return Stop::Blocked;
    }
    return Stop::Blocked;
}

// Tries the retain at `index`; deletes the pair and returns true when rule C applies.
bool moveRetain(Function &function, Block &block, size_t index, const CycleAnalysis &cycles,
                RcOptStats &stats) {
    auto &instructions = block.insts;
    const Value *root = rootOf(instructions[index]->ops[0]);
    if (!isTrackedRoot(root) || (root->vkind == ValueKind::Var && addressTaken(function, root)))
        return false;
    Pair pair{function, root, {instructions[index]->ops[0]}, 0};
    size_t release = 0;
    Stop stop = scanForRelease(block, index, pair, release);
    if (stop == Stop::Release) {
        if (!lastUseAfter(block, release, pair, true))
            return false;
        if (pair.heapWrite && rcOptMutation() != 10 && cycles.needsCandidate(instructions[index]->aux))
            return false;
        instructions.erase(instructions.begin() + (long)release);
        instructions.erase(instructions.begin() + (long)index);
        ++stats.moved;
        return true;
    }
    std::vector<SuccessorRelease> successors;
    if (stop != Stop::Terminator ||
        !findSuccessorReleases(block, pair, instructions[index]->aux, successors))
        return false;
    if (pair.heapWrite && rcOptMutation() != 10 && cycles.needsCandidate(instructions[index]->aux))
        return false;
    for (auto &successor : successors)
        successor.block->insts.erase(successor.block->insts.begin() + (long)successor.index);
    instructions.erase(instructions.begin() + (long)index);
    ++stats.moved;
    return true;
}

bool moveOnce(Function &function, Block &block, const CycleAnalysis &cycles, RcOptStats &stats) {
    for (size_t i = 0; i < block.insts.size(); ++i)
        if (block.insts[i]->op == Op::Retain && moveRetain(function, block, i, cycles, stats))
            return true;
    return false;
}

} // namespace

void moveRetains(Function &function, const CycleAnalysis &cycles, RcOptStats &stats) {
    for (auto &block : function.blocks)
        while (moveOnce(function, *block, cycles, stats)) {
        }
}

} // namespace saqut::hir
