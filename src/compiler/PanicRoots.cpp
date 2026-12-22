// Mirrors owning locals into the thread's held list (see PanicRoots.h). The updates are runtime
// calls placed right after each write of a variable and right before each release, so a slot is
// non-zero exactly while the variable owns a reference. rc-opt never removes a retain/release pair
// around such a call (rc-opt stops at any instruction it does not know).
#include "compiler/PanicRoots.h"

#include "compiler/CompilerMutation.h"

#include <unordered_set>

namespace saqut::compiler {

namespace {

hir::Type *longType(hir::Builder &builder) { return builder.intType(64, true); }

bool writes(const hir::Instruction &instruction, const hir::Var *variable) {
    return instruction.dest == variable ||
           (instruction.op == hir::Op::Init && instruction.ops[0] == variable);
}

// A variable whose address is taken is also written through `ref_store`: it cannot be mirrored.
std::unordered_set<const hir::Value *> addressTaken(const hir::Function &function) {
    std::unordered_set<const hir::Value *> taken;
    for (const auto &block : function.blocks)
        for (const auto &instruction : block->insts)
            if (instruction->op == hir::Op::VarRef)
                taken.insert(instruction->ops[0]);
    return taken;
}

} // namespace

PanicRoots::Frame &PanicRoots::frame() {
    Frame &frame = frames_[builder_.currentFunction()];
    if (frame.base == nullptr) {
        frame.base = builder_.declareVariable(longType(builder_), "held.base",
                                              builder_.constSigned(longType(builder_), 0));
        builder_.markVariableArtificial(frame.base);
    }
    return frame;
}

void PanicRoots::keep(hir::Var *variable) {
    Frame &current = frame();
    for (const auto &entry : current.variables)
        if (entry.second == variable)
            return;
    current.variables[current.slots++] = variable;
}

void PanicRoots::set(Frame &frame, unsigned slot, hir::Value *bits) {
    builder_.callRuntime(builder_.voidType(), "rt_held_set",
                         {frame.base, builder_.constSigned(longType(builder_), slot), bits});
}

void PanicRoots::clear(Frame &frame, unsigned slot) {
    if (compilerMutation() == 238) // mutation 238: a released local stays in the list
        return;
    set(frame, slot, builder_.constSigned(longType(builder_), 0));
}

int PanicRoots::hold(hir::Value *reference) {
    Frame &current = frame();
    unsigned slot = current.slots++;
    if (compilerMutation() != 239) // mutation 239: call temporaries are not listed
        set(current, slot, builder_.refBits(reference->type, reference));
    return static_cast<int>(slot);
}

void PanicRoots::drop(int slot) {
    if (compilerMutation() != 240) // mutation 240: a call temporary stays listed after the call
        clear(frame(), static_cast<unsigned>(slot));
}

void PanicRoots::instrument(hir::Function *function) {
    auto found = frames_.find(function);
    if (found == frames_.end())
        return;
    Frame &current = found->second;
    std::unordered_set<const hir::Value *> taken = addressTaken(*function);
    for (auto &block : function->blocks) {
        std::vector<std::unique_ptr<hir::Instruction>> original = std::move(block->insts);
        block->insts.clear();
        builder_.setInsertionBlock(block.get());
        bool entry = block.get() == function->blocks.front().get();
        auto enter = [&]() {
            builder_.assignTo(builder_.callRuntime(longType(builder_), "rt_held_enter", {}),
                              current.base);
            entry = false;
        };
        for (auto &instruction : original) {
            builder_.setCurrentLocation(instruction->loc);
            // the poll stays the first instruction of the entry block (K-103)
            if (entry && instruction->op != hir::Op::Safepoint)
                enter();
            if (instruction->op == hir::Op::Ret)
                builder_.callRuntime(builder_.voidType(), "rt_held_leave", {current.base});
            for (const auto &[slot, variable] : current.variables)
                if (instruction->op == hir::Op::Release && instruction->ops[0] == variable &&
                    taken.count(variable) == 0)
                    clear(current, slot);
            const hir::Instruction *added = instruction.get();
            block->insts.push_back(std::move(instruction));
            for (const auto &[slot, variable] : current.variables)
                if (writes(*added, variable) && taken.count(variable) == 0 &&
                    compilerMutation() != 237) // mutation 237: a written local is not listed
                    set(current, slot, builder_.refBits(variable->type, variable));
        }
    }
}

} // namespace saqut::compiler
