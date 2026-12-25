// The arguments of an `extern` call, the call itself and what it gave back (DECISIONS.md K-164).
// The compiler hands over one value after the other; the call places them by the SysV x86-64
// rules for scalars, so no code per signature is generated and JIT and AOT behave the same. Every
// check that can panic happens here, on the green stack, before C runs.
#include "runtime/RuntimeFunctions.h"
#include "runtime/foreign_handles.h"
#include "runtime/foreign_stack.h"
#include "runtime/foreign_values.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>

namespace {

// What the assembler below reads and writes; the offsets are used there.
struct ForeignRegisters {
    uint64_t integer[6]; // rdi rsi rdx rcx r8 r9
    uint64_t real[8];    // xmm0..xmm7
    const uint64_t *stack;
    uint64_t stackCount;
    void *function;
    uint64_t integerResult; // rax
    uint64_t realResult;    // xmm0
};
static_assert(offsetof(ForeignRegisters, real) == 48 && offsetof(ForeignRegisters, stack) == 112 &&
              offsetof(ForeignRegisters, stackCount) == 120 &&
              offsetof(ForeignRegisters, function) == 128 &&
              offsetof(ForeignRegisters, integerResult) == 136 &&
              offsetof(ForeignRegisters, realResult) == 144);

} // namespace

// rt_foreign_invoke(registers): the call of a C function with these registers and stack words, the
// stack 16-aligned at the `call`.
asm(R"(
    .text
    .globl rt_foreign_invoke
    .type rt_foreign_invoke, @function
rt_foreign_invoke:
    .cfi_startproc
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset %rbp, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register %rbp
    pushq %rbx
    .cfi_offset %rbx, -24
    subq $8, %rsp
    movq %rdi, %rbx
    movq 120(%rbx), %rcx
    leaq 15(,%rcx,8), %rax
    andq $-16, %rax
    subq %rax, %rsp
    andq $-16, %rsp
    movq 112(%rbx), %rsi
    xorq %rdx, %rdx
1:  cmpq %rcx, %rdx
    jae 2f
    movq (%rsi,%rdx,8), %rax
    movq %rax, (%rsp,%rdx,8)
    incq %rdx
    jmp 1b
2:  movq 48(%rbx), %xmm0
    movq 56(%rbx), %xmm1
    movq 64(%rbx), %xmm2
    movq 72(%rbx), %xmm3
    movq 80(%rbx), %xmm4
    movq 88(%rbx), %xmm5
    movq 96(%rbx), %xmm6
    movq 104(%rbx), %xmm7
    movq 0(%rbx), %rdi
    movq 8(%rbx), %rsi
    movq 16(%rbx), %rdx
    movq 24(%rbx), %rcx
    movq 32(%rbx), %r8
    movq 40(%rbx), %r9
    movl $8, %eax
    callq *128(%rbx)
    movq %rax, 136(%rbx)
    movq %xmm0, 144(%rbx)
    movq -8(%rbp), %rbx
    movq %rbp, %rsp
    popq %rbp
    .cfi_def_cfa %rsp, 8
    ret
    .cfi_endproc
    .size rt_foreign_invoke, .-rt_foreign_invoke
)");
extern "C" void rt_foreign_invoke(ForeignRegisters *registers);

namespace saqut::rt {

namespace {

ForeignFrame &frame() { return currentThread()->foreign; }

} // namespace

std::string foreignFunctionName() { return std::string(stringBytes(frame().function)); }

void foreignRaise(int32_t code) {
    const ForeignFrame &call = frame();
    rt_panic(code, call.file ? stringText(call.file) : nullptr, call.line, call.column);
}

void foreignFail() { foreignRaise(PANIC_FOREIGN); }

uint64_t foreignIntegerBits(int64_t value, ForeignKind kind) {
    int64_t low = 0, high = 0;
    switch (kind) {
    case ForeignKind::Int8:
        low = INT8_MIN, high = INT8_MAX;
        break;
    case ForeignKind::Int16:
        low = INT16_MIN, high = INT16_MAX;
        break;
    case ForeignKind::Uint16:
        low = 0, high = UINT16_MAX;
        break;
    default: // the saQut type of every other kind is as wide as the C type
        return static_cast<uint64_t>(value);
    }
    if (value < low || value > high)
        foreignRaise(PANIC_CONV);
    return static_cast<uint64_t>(value);
}

uint64_t foreignRealBits(double value, ForeignKind kind) {
    uint64_t bits = 0;
    if (kind != ForeignKind::Float32) {
        std::memcpy(&bits, &value, sizeof value);
        return bits;
    }
    if (std::isfinite(value) && std::fabs(value) > FLT_MAX)
        foreignRaise(PANIC_CONV);
    float narrow = static_cast<float>(value);
    std::memcpy(&bits, &narrow, sizeof narrow);
    return bits;
}

int64_t foreignFromBits(uint64_t bits, ForeignKind kind) {
    switch (kind) {
    case ForeignKind::Bool:
        return static_cast<uint8_t>(bits) != 0;
    case ForeignKind::Byte:
        return static_cast<uint8_t>(bits);
    case ForeignKind::Int8:
        return static_cast<int8_t>(bits);
    case ForeignKind::Int16:
        return static_cast<int16_t>(bits);
    case ForeignKind::Uint16:
        return static_cast<uint16_t>(bits);
    case ForeignKind::Int32:
        return static_cast<int32_t>(bits);
    case ForeignKind::Uint32:
        return static_cast<uint32_t>(bits);
    default:
        return static_cast<int64_t>(bits);
    }
}

double foreignRealFromBits(uint64_t bits, ForeignKind kind) {
    if (kind == ForeignKind::Float32) {
        float narrow;
        std::memcpy(&narrow, &bits, sizeof narrow);
        return narrow;
    }
    double value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

namespace {

void place(int32_t index, uint64_t word, bool real) {
    ForeignFrame &call = frame();
    call.words[index] = word;
    uint64_t bit = uint64_t{1} << index;
    call.realMask = real ? call.realMask | bit : call.realMask & ~bit;
}

struct Spill {
    ForeignRegisters registers{};
    uint64_t stack[kMaxForeignParameters];
};

void invokeThere(void *registers) { rt_foreign_invoke(static_cast<ForeignRegisters *>(registers)); }

// The first six integer and the first eight real arguments go in registers, the rest on the stack
// in their order.
void invoke(int64_t function, int32_t count, Spill &call) {
    const ForeignFrame &arguments = frame();
    size_t integers = 0, reals = 0, spilled = 0;
    for (int32_t i = 0; i < count; ++i) {
        uint64_t word = arguments.words[i];
        if (arguments.realMask >> i & 1) {
            if (reals < 8)
                call.registers.real[reals++] = word;
            else
                call.stack[spilled++] = word;
        } else if (integers < 6) {
            call.registers.integer[integers++] = word;
        } else {
            call.stack[spilled++] = word;
        }
    }
    call.registers.stack = call.stack;
    call.registers.stackCount = spilled;
    call.registers.function = reinterpret_cast<void *>(function);
    // mutation 1084: a function that is not loaded is called
    if (function == 0 && compilerMutation() != 1084) {
        setForeignPanic("the C function `" + foreignFunctionName() +
                        "` is not loaded: call `load()` of its `extern optional` block first");
        foreignFail();
    }
    // every check has passed: the handles the call closes are gone from here on
    for (uint64_t mask = arguments.closeMask; mask != 0; mask &= mask - 1)
        foreignHandleRetire(static_cast<int64_t>(arguments.cells[__builtin_ctzll(mask)]));
    runOnForeignStack(invokeThere, &call.registers);
}

} // namespace

extern "C" {

using namespace saqut::rt;

void rt_foreign_site(void *file, int32_t line, int32_t column, void *function) {
    ForeignFrame &call = frame();
    call.file = file;
    call.line = line;
    call.column = column;
    call.function = function;
    call.closeMask = 0;
    call.frees = 0;
    call.structs.clear(); // of the call before this one
}

void rt_foreign_frees(int64_t function) { frame().frees = function; }

// A handle argument: the pointer behind it, NULL for a `null` of `opt<Ad>`.
void rt_foreign_handle(int32_t index, void *value, int32_t closes) {
    int64_t pointer = 0;
    if (value != nullptr) {
        ForeignHandle handle = foreignHandle(static_cast<ObjHeader *>(value));
        if (!handle.live) {
            setForeignPanic("the handle was already closed");
            foreignFail();
        }
        pointer = handle.pointer;
        if (closes) {
            if (handle.borrowed) {
                setForeignPanic(
                    "the handle is borrowed: it belongs to the C library and cannot be closed");
                foreignFail();
            }
            ForeignFrame &call = frame();
            call.cells[index] = static_cast<uint64_t>(handle.id);
            call.closeMask |= uint64_t{1} << index;
        }
    }
    place(index, static_cast<uint64_t>(pointer), false);
}

void rt_foreign_word(int32_t index, int64_t value, int32_t kind) {
    place(index, foreignIntegerBits(value, static_cast<ForeignKind>(kind)), false);
}

void rt_foreign_real(int32_t index, double value, int32_t kind) {
    place(index, foreignRealBits(value, static_cast<ForeignKind>(kind)), true);
}

void rt_foreign_reference(int32_t index, void *reference, int32_t kind) {
    // an empty array may have no data block: C still gets an address it may hold
    static thread_local int64_t empty[2];
    const void *address = nullptr;
    ForeignKind what = static_cast<ForeignKind>(kind);
    // mutation 1089: `null` for an optional array gives C an address
    if (what == ForeignKind::OptionalArray && reference == nullptr) {
        if (compilerMutation() == 1089)
            address = empty;
    } else if (what == ForeignKind::Array || what == ForeignKind::OptionalArray) {
        auto *array = static_cast<ArrayHeader *>(reference);
        // a frozen array is read by other threads and C may write what it is given (K-171). The
        // types refuse a `shared` array already; this holds should a frozen one get past them.
        if (array->rc < 0) {
            setForeignPanic("a frozen (shared) array cannot be passed to the C function `" +
                            foreignFunctionName() +
                            "`: C may write into it; pass a copy (`copy values`)");
            foreignFail();
        }
        address = array->len > 0 ? array->data : empty;
    } else if (reference != nullptr) {
        if (stringBytes(reference).find('\0') != std::string_view::npos) {
            setForeignPanic("a string with a zero byte cannot be passed to the C function `" +
                            foreignFunctionName() + "`");
            foreignFail();
        }
        address = stringText(reference);
    }
    place(index, reinterpret_cast<uint64_t>(address), false);
}

void rt_foreign_out(int32_t index, int64_t value, int32_t kind) {
    ForeignFrame &call = frame();
    call.cells[index] = foreignIntegerBits(value, static_cast<ForeignKind>(kind));
    place(index, reinterpret_cast<uint64_t>(&call.cells[index]), false);
}

void rt_foreign_out_real(int32_t index, double value, int32_t kind) {
    ForeignFrame &call = frame();
    call.cells[index] = foreignRealBits(value, static_cast<ForeignKind>(kind));
    place(index, reinterpret_cast<uint64_t>(&call.cells[index]), false);
}

int64_t rt_foreign_call(int64_t function, int32_t count, int32_t kind) {
    Spill call;
    invoke(function, count, call);
    return foreignFromBits(call.registers.integerResult, static_cast<ForeignKind>(kind));
}

double rt_foreign_call_real(int64_t function, int32_t count, int32_t kind) {
    Spill call;
    invoke(function, count, call);
    return foreignRealFromBits(call.registers.realResult, static_cast<ForeignKind>(kind));
}

// What C gave is the caller's to give back once it is copied, if the declaration says `frees`.
// Mutation 1085: it is kept
void rt_foreign_release(int64_t pointer) {
    int64_t release = frame().frees;
    if (pointer == 0 || release == 0 || compilerMutation() == 1085)
        return;
    ForeignFrame &again = frame();
    again.words[0] = static_cast<uint64_t>(pointer);
    again.realMask = 0;
    again.closeMask = 0;
    Spill back;
    invoke(release, 1, back);
}

int64_t rt_foreign_call_string(int64_t function, int32_t count) {
    Spill call;
    invoke(function, count, call);
    auto *text = reinterpret_cast<const char *>(call.registers.integerResult);
    if (text == nullptr) // a `string` is looked at by rt_foreign_require_text
        return 0;
    void *copy = makeString(text);
    rt_foreign_release(reinterpret_cast<int64_t>(text));
    return reinterpret_cast<int64_t>(copy);
}

// A `string` result, after every handle of the call is owned.
void rt_foreign_require_text(int64_t text) {
    // mutation 1130: the message is still alive at the panic, which leaves it behind
    if (text == 0 && compilerMutation() == 1130) {
        std::string alive = "the C function `" + foreignFunctionName() +
                            "` returned NULL; declare it `opt<string>` to accept that";
        setForeignPanic(alive);
        foreignFail();
    }
    if (text == 0) {
        setForeignPanic("the C function `" + foreignFunctionName() +
                        "` returned NULL; declare it `opt<string>` to accept that");
        foreignFail();
    }
}

int64_t rt_foreign_written(int32_t index, int32_t kind) {
    return foreignFromBits(frame().cells[index], static_cast<ForeignKind>(kind));
}

double rt_foreign_written_real(int32_t index, int32_t kind) {
    return foreignRealFromBits(frame().cells[index], static_cast<ForeignKind>(kind));
}

} // extern "C"
} // namespace saqut::rt
