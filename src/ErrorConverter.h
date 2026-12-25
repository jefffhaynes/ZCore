#pragma once

#include "ReturnCode.h"
#include "errno.h"

#if defined(CONFIG_HAS_NRFX)
#include <nrfx.h>
#endif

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
            case -ESRCH: return ReturnCode::NotFound;
            case -EBUSY:
            case -EALREADY:
            case -EAGAIN: return ReturnCode::Busy;
            case -ETIMEDOUT: return ReturnCode::Timeout;
            case -EINVAL: return ReturnCode::InvalidArgument;
            case -ENOMEM: return ReturnCode::OutOfMemory;
            case -ENOSPC: return ReturnCode::NoSpace;
            case -ENOTSUP: return ReturnCode::NotSupported;
            case -ENOTCONN:
            case -ECONNRESET:
            case -EPIPE: return ReturnCode::Disconnected;
            default: return ReturnCode::InvalidOperation;
        }
    }

    // For the kernel's own waits, such as k_sem_take. When the time runs out they return -EAGAIN, and when
    // told not to wait -EBUSY or -ENOMSG. A driver's -EAGAIN mostly means to try again, so Convert gives
    // Busy for it.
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