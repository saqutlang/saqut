// Everything of the debugger that depends on x86-64 (DECISIONS.md K-135): registers, the
// breakpoint instruction, single stepping, the frame-pointer chain, the saved context of a parked
// green thread (runtime/context.cpp) and the trap with which the debuggee announces itself.
#pragma once

#include <cstdint>
#include <sys/types.h>

namespace saqut::debugger {

// Indexed by DWARF register number: rax rdx rcx rbx rsi rdi rbp rsp r8..r15 rip.
struct Registers {
    static constexpr unsigned kRax = 0, kRdx = 1, kRcx = 2, kRbx = 3, kRsi = 4, kRdi = 5,
                              kFrame = 6, kStack = 7, kPc = 16, kCount = 17;
    uint64_t value[kCount] = {};

    uint64_t pc() const { return value[kPc]; }
    uint64_t stackPointer() const { return value[kStack]; }
    uint64_t framePointer() const { return value[kFrame]; }
};

constexpr uint8_t kBreakpointByte = 0xCC;
// Where the replaced instruction starts, given the program counter after the trap.
constexpr uint64_t breakpointAddress(uint64_t pcAfterTrap) { return pcAfterTrap - 1; }

bool readRegisters(pid_t thread, Registers &registers);
bool writeProgramCounter(pid_t thread, uint64_t pc);
bool singleStep(pid_t thread, int signal);

// The registers of a parked green thread, from the frame `rt_ctx_switch` pushed. `savedWords` are
// the eight words at its saved stack pointer.
constexpr unsigned kSavedContextWords = 8;
Registers registersOfSavedContext(uint64_t savedStackPointer, const uint64_t *savedWords);

// Frame pointer chain: [rbp] is the caller's rbp, [rbp+8] the return address.
constexpr uint64_t kReturnAddressOffset = 8;
constexpr uint64_t kCallerStackOffset = 16;

// The arguments of a function at its first instruction (System V).
uint64_t argument(const Registers &registers, unsigned index);

// Debuggee side: traps into the tracer with `information` in a register.
void trapWithInformation(const void *information);
inline uint64_t trapInformation(const Registers &registers) {
    return registers.value[Registers::kRax];
}

} // namespace saqut::debugger
