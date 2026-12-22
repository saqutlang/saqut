// The stack walk (Stack.h).
#include "debugger/Stack.h"

namespace saqut::debugger {

namespace {

// The caller of a frame of generated code.
bool generatedCaller(const TracedProcess &process, const Function *function, bool innermost,
                     Registers &registers) {
    uint64_t pc = registers.pc();
    uint64_t top = registers.stackPointer();
    uint64_t returnSlot = 0, callerStack = 0, callerFrame = registers.framePointer();
    uint8_t instruction = 0;
    // the innermost frame may stand in its prologue or on its `ret`: rbp is not its own there
    if (innermost && function != nullptr && process.read(pc, instruction) &&
        (pc == function->low || instruction == 0xC3)) {
        returnSlot = top;
    } else if (innermost && function != nullptr && pc == function->low + 1) {
        returnSlot = top + 8;
    } else {
        uint64_t base = registers.framePointer();
        if (!process.read(base, callerFrame))
            return false;
        returnSlot = base + kReturnAddressOffset;
    }
    callerStack = returnSlot + 8;
    uint64_t address = 0;
    if (!process.read(returnSlot, address))
        return false;
    registers.value[Registers::kPc] = address;
    registers.value[Registers::kStack] = callerStack;
    registers.value[Registers::kFrame] = callerFrame;
    return true;
}

} // namespace

StackWalk walkStack(const TracedProcess &process, const Symbols &symbols, NativeFrames &native,
                    Registers registers, size_t limit) {
    StackWalk walk;
    bool innermost = true;
    for (size_t depth = 0; depth < limit * 2 + 64 && walk.frames.size() < limit; ++depth) {
        uint64_t pc = registers.pc();
        if (pc == 0)
            break;
        uint64_t address = innermost ? pc : pc - 1;
        const Function *function = symbols.functionAt(address);
        uint64_t top = registers.stackPointer();
        if (function != nullptr) {
            walk.frames.push_back({function, pc, address, registers.framePointer()});
            if (!generatedCaller(process, function, innermost, registers))
                break;
        } else {
            std::string name = native.symbolAt(process, address);
            if (walk.frames.empty() && !name.empty())
                walk.nativeCalls.push_back(name);
            // code without symbols (the JIT's entry function) keeps frame pointers
            if (!native.unwind(process, address, registers) &&
                !generatedCaller(process, nullptr, false, registers))
                break;
        }
        if (registers.stackPointer() <= top)
            break;
        innermost = false;
    }
    return walk;
}

} // namespace saqut::debugger
