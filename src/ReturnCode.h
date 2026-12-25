#pragma once


// The compiler warns where one is dropped. Cast it to void where that's right, and say why if it isn't plain.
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
