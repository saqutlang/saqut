// Context switch of green threads (x86_64 only, NEXT-MISSION C1). rt_ctx_switch saves the callee-saved
// registers, the MXCSR and the x87 control word on the old stack, stores the stack pointer in `from`, loads
// the one of `to` and returns on the new stack. A new thread's stack holds a frame that "returns" into
// rt_ctx_start, which calls the entry function with the thread record in rdi.
#include "runtime/isolate.h"

#ifdef SAQUT_ASAN_BUILD
#include <sanitizer/common_interface_defs.h>
#endif

#if !defined(__x86_64__)
#error "the green thread runtime supports x86_64 only (PLAN.md)"
#endif

#define SQT_STR2(x) #x
#define SQT_STR(x) SQT_STR2(x)
#define SQT_SAVED_SP_OFFSET 32
static_assert(SQT_SAVED_SP_OFFSET == 32, "keep in step with offsetof(GreenThread, savedStackPointer)");

asm("    .text\n"
    "    .globl rt_ctx_switch\n"
    "    .type rt_ctx_switch, @function\n"
    "rt_ctx_switch:\n"
    "    pushq %rbp\n    pushq %rbx\n    pushq %r12\n    pushq %r13\n    pushq %r14\n    pushq %r15\n"
    "    subq $8, %rsp\n    stmxcsr (%rsp)\n    fnstcw 4(%rsp)\n"
    "    movq %rsp, " SQT_STR(SQT_SAVED_SP_OFFSET) "(%rdi)\n"
    "    movq " SQT_STR(SQT_SAVED_SP_OFFSET) "(%rsi), %rsp\n"
    "    ldmxcsr (%rsp)\n    fldcw 4(%rsp)\n    addq $8, %rsp\n"
    "    popq %r15\n    popq %r14\n    popq %r13\n    popq %r12\n    popq %rbx\n    popq %rbp\n"
    "    ret\n"
    "    .size rt_ctx_switch, .-rt_ctx_switch\n"
    "    .globl rt_ctx_start\n"
    "    .type rt_ctx_start, @function\n"
    "rt_ctx_start:\n"
    "    movq %r13, %rdi\n"
    "    callq *%r12\n"
    "    ud2\n"
    "    .size rt_ctx_start, .-rt_ctx_start\n");

extern "C" void rt_ctx_switch(saqut::rt::GreenThread *from, saqut::rt::GreenThread *to);
extern "C" void rt_ctx_start();

namespace saqut::rt {

void contextSwitch(GreenThread *from, GreenThread *to) {
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_start_switch_fiber(&from->asanFakeStack, to->guardHigh, to->usableBytes);
    rt_ctx_switch(from, to);
    __sanitizer_finish_switch_fiber(from->asanFakeStack, nullptr, nullptr);
#else
    rt_ctx_switch(from, to);
#endif
}

// First thing a new thread does (it arrives without going through contextSwitch's tail).
void contextArrived() {
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(nullptr, nullptr, nullptr);
#endif
}

// Prepares the first switch into `thread`: the frame rt_ctx_switch unwinds, then rt_ctx_start calls `entry(thread)`.
void contextPrepare(GreenThread *thread, void (*entry)(GreenThread *)) {
    auto *top = reinterpret_cast<uint64_t *>(thread->stackTop);
    uint64_t *frame = top - 10; // 8 slots + 16 bytes: the stack is 16-aligned after the final `ret`
    uint32_t mxcsr = 0x1F80;
    uint16_t x87 = 0x037F;
    frame[0] = (uint64_t)mxcsr | ((uint64_t)x87 << 32);
    frame[1] = 0;                              // r15
    frame[2] = 0;                              // r14
    frame[3] = (uint64_t)thread;               // r13
    frame[4] = reinterpret_cast<uint64_t>(entry); // r12
    frame[5] = 0;                              // rbx
    frame[6] = 0;                              // rbp
    frame[7] = reinterpret_cast<uint64_t>(&rt_ctx_start);
    thread->savedStackPointer = frame;
}

} // namespace saqut::rt
