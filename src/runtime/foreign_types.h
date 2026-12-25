// The values that cross an `extern` call (DECISIONS.md K-164), as the compiler and the runtime
// name them. The C types of a block (`i8`, `f32`, `size_t`, ...) are kinds of their own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace saqut::rt {

enum class ForeignKind : int32_t {
    Void,
    Bool,
    Byte,
    Int8,
    Int16,
    Uint16,
    Int32,
    Uint32,
    Int64,
    Uint64,
    Float32,
    Float64,
    String,
    OptionalString,
    Array,          // the address of the elements of a number array
    Handle,         // the pointer behind a `handle`
    OptionalHandle, // `opt<Ad>`: NULL both ways
    OptionalArray,  // `opt<int[]>`: NULL for `null`
    Struct,         // the address of a copy of a `struct` of the block
    OptionalStruct, // `opt<S>`: NULL both ways
};

// What `rt_foreign_handle_result` is told about a pointer.
inline constexpr int32_t kHandleWritten = 1;  // C wrote it into an `out` parameter
inline constexpr int32_t kHandleBorrowed = 2; // the function is declared `borrowed`

// The most parameters an `extern` function may have.
inline constexpr size_t kMaxForeignParameters = 32;

// What a thread has prepared for its next `extern` call, and what the call wrote back.
struct ForeignFrame {
    uint64_t words[kMaxForeignParameters]; // the arguments, in the order of the declaration
    uint64_t cells[kMaxForeignParameters]; // what `out` parameters point to
    uint64_t realMask = 0;                 // bit i: argument i travels in an SSE register
    int64_t frees = 0;          // the function that takes the returned text back; 0: none
    uint64_t closeMask = 0;     // bit i: the call ends the handle numbered cells[i]
    const void *file = nullptr; // the saQut string of the call site
    int32_t line = 0;
    int32_t column = 0;
    const void *function = nullptr;                   // the saQut string of the C function's name
    std::vector<std::unique_ptr<uint64_t[]>> structs; // what C is given of `struct`s
};

} // namespace saqut::rt
