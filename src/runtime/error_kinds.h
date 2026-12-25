// The members of the built-in enum `ErrorType` (DECISIONS.md K-169), in the order of their
// values: the compiler declares the enum from this list and the runtime names the same numbers.
#pragma once

#include <cstdint>

#define SAQUT_ERROR_KINDS(kind)                                                                    \
    kind(Other) kind(NotFound) kind(AlreadyExists) kind(PermissionDenied) kind(TimedOut)           \
        kind(Closed) kind(ConnectionFailed) kind(InvalidData) kind(InvalidArgument)                \
            kind(Unsupported) kind(LimitReached)

namespace saqut::rt {

enum class ErrorKind : int32_t {
#define SAQUT_ERROR_KIND_MEMBER(name) name,
    SAQUT_ERROR_KINDS(SAQUT_ERROR_KIND_MEMBER)
#undef SAQUT_ERROR_KIND_MEMBER
};

} // namespace saqut::rt
