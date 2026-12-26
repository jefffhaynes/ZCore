#pragma once

namespace ZCore
{

enum class [[nodiscard]] ReturnCode
{
    Success,
    InvalidOperation,
    NotFound,
    NotSupported,
    NotImplemented,
    InvalidArgument,
    OutOfRange,
    NullArgument,
    InvalidLength,
    InvalidData,
    InvalidState,
    OutOfMemory,
    Timeout,
    Busy,
    IoError,
    NoSpace,
    Disconnected
};

}

// Callers pass a variable named rc, so the macro's own can't have that name.
// The ... takes a call with a comma in its template arguments.
#define CHECK_RETURN_CODE(...)                      \
    do                                              \
    {                                               \
        const auto rc_ = (__VA_ARGS__);             \
        if (rc_ != ::ZCore::ReturnCode::Success)    \
        {                                           \
            return rc_;                             \
        }                                           \
    } while (0)
