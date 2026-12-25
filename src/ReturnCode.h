#pragma once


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


#define CHECK_RETURN_CODE(rc)               \
    do                                      \
    {                                       \
        if ((rc) != ReturnCode::Success)    \
        {                                   \
            return (rc);                    \
        }                                   \
    } while (0)
