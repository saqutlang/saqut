// Why a foreign function of std failed, as the `type` and `code` of an Error (DECISIONS.md
// K-169): the one table from an `errno` or a reason of ffi.h to an ErrorType. The text stays
// with `rt_ffi_error_reason`.
#include "runtime/ffi.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/error_kinds.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstring>

namespace saqut::rt {

namespace {

ErrorKind kindOfReason(int reason) {
    switch (reason) {
    case kErrorZeroByte:
    case kErrorNotRegular:
    case kErrorSameFile:
    case kErrorDotPath:
    case kErrorRange:
    case kErrorZeroArgument:
    case kErrorVariableName:
    case kErrorZeroVariable:
    case kErrorMaximum:
    case kErrorPrefix:
    case kErrorArgument:
        return ErrorKind::InvalidArgument;
    case kErrorTooLarge:
    case kErrorOutputTooLarge:
    case kErrorLineTooLong:
        return ErrorKind::LimitReached;
    case kErrorInputClosed:
    case kErrorFileClosed:
    case kErrorClosed:
        return ErrorKind::Closed;
    case kErrorNotTerminal:
        return ErrorKind::Unsupported;
    case kErrorTimedOut:
        return ErrorKind::TimedOut;
    case kErrorNoHost:
        return ErrorKind::NotFound;
    case kErrorData:
        return ErrorKind::InvalidData;
    default:
        return ErrorKind::Other;
    }
}

ErrorKind kindOfSystemError(int error) {
    switch (error) {
    case ENOENT:
    case ESRCH:
        return ErrorKind::NotFound;
    case EEXIST:
    case EADDRINUSE:
        return ErrorKind::AlreadyExists;
    case EACCES:
    case EPERM:
    case EROFS:
        return ErrorKind::PermissionDenied;
    case ETIMEDOUT:
        return ErrorKind::TimedOut;
    case EPIPE:
    case ENOTCONN:
    case ESHUTDOWN:
        return ErrorKind::Closed;
    case ECONNREFUSED:
    case ECONNRESET:
    case ECONNABORTED:
    case ENETUNREACH:
    case EHOSTUNREACH:
    case ENETDOWN:
    case EHOSTDOWN:
        return ErrorKind::ConnectionFailed;
    case EILSEQ:
        return ErrorKind::InvalidData;
    case EINVAL:
    case ENAMETOOLONG:
    case EISDIR:
    case ENOTDIR:
    case ENOTEMPTY:
    case ELOOP:
    case EXDEV:
        return ErrorKind::InvalidArgument;
    case ENOSYS:
    case EOPNOTSUPP:
    case EAFNOSUPPORT:
        return ErrorKind::Unsupported;
    case EMFILE:
    case ENFILE:
    case ENOMEM:
    case ENOSPC:
    case EDQUOT:
    case EFBIG:
    case E2BIG:
        return ErrorKind::LimitReached;
    default:
        return ErrorKind::Other;
    }
}

} // namespace

extern "C" {

int32_t rt_ffi_error_kind() {
    int error = currentThread()->foreignError;
    // mutation 1044: every failure of the system is `Other`
    if (compilerMutation() == 1044)
        return static_cast<int32_t>(ErrorKind::Other);
    return static_cast<int32_t>(error > 0 ? kindOfSystemError(error) : kindOfReason(error));
}

void *rt_ffi_error_code() {
    stackHeadroom();
    int error = currentThread()->foreignError;
    const char *name = error > 0 ? strerrorname_np(error) : nullptr;
    return makeString(name != nullptr ? name : "");
}

} // extern "C"

} // namespace saqut::rt
