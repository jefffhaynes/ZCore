#pragma once

#include <errno.h>
#include <type_traits>
#include "ReturnCode.h"

class ErrorConverter
{
public:
    static constexpr ReturnCode Convert(int err)
    {
        if(err >= 0)
        {
            return ReturnCode::Success;
        }

        switch(err)
        {
            case -EIO: return ReturnCode::IoError;
            case -ENOENT:
            case -ESRCH:
            case -ENODEV:
            case -ENXIO: return ReturnCode::NotFound;
            case -EBUSY:
            case -EALREADY:
            case -EADDRINUSE:
            case -EAGAIN: return ReturnCode::Busy;
            case -ETIMEDOUT: return ReturnCode::Timeout;
            case -EINVAL: return ReturnCode::InvalidArgument;
            case -EMSGSIZE:
            case -ENAMETOOLONG: return ReturnCode::InvalidLength;
            case -EBADMSG: return ReturnCode::InvalidData;
            case -ENOMEM:
            case -ENOBUFS:
            case -ENFILE:
            case -EMFILE: return ReturnCode::OutOfMemory;
            case -ENOSPC: return ReturnCode::NoSpace;
            case -ENOTSUP:
            case -ENOSYS: return ReturnCode::NotSupported;
            case -ENOTCONN:
            case -ECONNRESET:
            case -ECONNREFUSED:
            case -ECONNABORTED:
            case -EHOSTUNREACH:
            case -ENETUNREACH:
            case -ENETDOWN:
            case -ENETRESET:
            case -EPIPE: return ReturnCode::Disconnected;
            default: return ReturnCode::InvalidOperation;
        }
    }

    // For the kernel's own waits, where -EAGAIN means the time ran out. From a driver it mostly means to try again.
    static constexpr ReturnCode ConvertWait(int err)
    {
        switch(err)
        {
            case -EAGAIN:
            case -EBUSY:
            case -ENOMSG: return ReturnCode::Timeout;
            default: return Convert(err);
        }
    }

    // Another library's errors, such as nrfx's, can be positive, and as an int would pass for a count.
    template<typename T> requires std::is_enum_v<T>
    static ReturnCode Convert(T err) = delete;
};
