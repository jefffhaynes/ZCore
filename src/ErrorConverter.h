#pragma once

#include <errno.h>
#include "ReturnCode.h"

#if defined(CONFIG_HAS_NRFX)
#include <nrfx.h>
#include <drivers/nrfx_errors.h>
#endif

namespace ZCore
{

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

#if defined(CONFIG_HAS_NRFX)
    // From nrfx 4 on, its drivers return Zephyr's errors instead.
    static ReturnCode Convert(nrfx_err_t err)
    {
        switch (err)
        {
            case NRFX_SUCCESS: return ReturnCode::Success;
            case NRFX_ERROR_NO_MEM: return ReturnCode::OutOfMemory;
            case NRFX_ERROR_NOT_SUPPORTED: return ReturnCode::NotSupported;
            case NRFX_ERROR_INVALID_PARAM: return ReturnCode::InvalidArgument;
            case NRFX_ERROR_INVALID_STATE: return ReturnCode::InvalidState;
            case NRFX_ERROR_INVALID_LENGTH: return ReturnCode::InvalidLength;
            case NRFX_ERROR_TIMEOUT: return ReturnCode::Timeout;
            case NRFX_ERROR_NULL: return ReturnCode::NullArgument;
            case NRFX_ERROR_BUSY: return ReturnCode::Busy;
            default: return ReturnCode::InvalidOperation;
        }
    }
#endif
};

}
