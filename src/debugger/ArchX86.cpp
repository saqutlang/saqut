// x86-64 side of the debugger (ArchX86.h).
#include "debugger/ArchX86.h"

#include <sys/ptrace.h>
#include <sys/user.h>

#include <cstddef>

#if !defined(__x86_64__)
#error "the debugger supports x86_64 only (DECISIONS.md K-135)"
#endif

namespace saqut::debugger {

bool readRegisters(pid_t thread, Registers &registers) {
    user_regs_struct raw{};
    if (ptrace(PTRACE_GETREGS, thread, nullptr, &raw) != 0)
        return false;
    const unsigned long long ordered[Registers::kCount] = {
        raw.rax, raw.rdx, raw.rcx, raw.rbx, raw.rsi, raw.rdi, raw.rbp, raw.rsp, raw.r8,
        raw.r9,  raw.r10, raw.r11, raw.r12, raw.r13, raw.r14, raw.r15, raw.rip};
    for (unsigned i = 0; i < Registers::kCount; ++i)
        registers.value[i] = ordered[i];
    return true;
}

bool writeProgramCounter(pid_t thread, uint64_t pc) {
    return ptrace(PTRACE_POKEUSER, thread, offsetof(user_regs_struct, rip), pc) == 0;
}

bool singleStep(pid_t thread, int signal) {
    return ptrace(PTRACE_SINGLESTEP, thread, nullptr, static_cast<long>(signal)) == 0;
}

// rt_ctx_switch leaves: [mxcsr/x87][r15][r14][r13][r12][rbx][rbp][return address].
Registers registersOfSavedContext(uint64_t savedStackPointer, const uint64_t *savedWords) {
    Registers registers;
    registers.value[15] = savedWords[1];
    registers.value[14] = savedWords[2];
    registers.value[13] = savedWords[3];
    registers.value[12] = savedWords[4];
    registers.value[Registers::kRbx] = savedWords[5];
    registers.value[Registers::kFrame] = savedWords[6];
    registers.value[Registers::kPc] = savedWords[7];
    registers.value[Registers::kStack] = savedStackPointer + kSavedContextWords * 8;
    return registers;
}

uint64_t argument(const Registers &registers, unsigned index) {
    static const unsigned order[] = {Registers::kRdi, Registers::kRsi, Registers::kRdx,
                                     Registers::kRcx};
    return index < 4 ? registers.value[order[index]] : 0;
}

void trapWithInformation(const void *information) {
    asm volatile("int3" : : "a"(information) : "memory");
}

} // namespace saqut::debugger
