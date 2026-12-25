#pragma once

#include "ErrorConverter.h"

namespace ErrorConverterTests
{
    static_assert(ErrorConverter::Convert(0) == ReturnCode::Success);
    static_assert(ErrorConverter::Convert(5) == ReturnCode::Success, "a count isn't an error");

    static_assert(ErrorConverter::Convert(-EIO) == ReturnCode::IoError);
    static_assert(ErrorConverter::Convert(-ENOENT) == ReturnCode::NotFound);
    static_assert(ErrorConverter::Convert(-EBUSY) == ReturnCode::Busy);
    static_assert(ErrorConverter::Convert(-EAGAIN) == ReturnCode::Busy, "a driver's EAGAIN means to try again");
    static_assert(ErrorConverter::Convert(-ETIMEDOUT) == ReturnCode::Timeout);
    static_assert(ErrorConverter::Convert(-EINVAL) == ReturnCode::InvalidArgument);
    static_assert(ErrorConverter::Convert(-ENOSPC) == ReturnCode::NoSpace);
    static_assert(ErrorConverter::Convert(-ECONNRESET) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-EPERM) == ReturnCode::InvalidOperation);

    static_assert(ErrorConverter::ConvertWait(0) == ReturnCode::Success);
    static_assert(ErrorConverter::ConvertWait(-EAGAIN) == ReturnCode::Timeout);
    static_assert(ErrorConverter::ConvertWait(-EBUSY) == ReturnCode::Timeout);
    static_assert(ErrorConverter::ConvertWait(-ENOMSG) == ReturnCode::Timeout);
    static_assert(ErrorConverter::ConvertWait(-EINVAL) == ReturnCode::InvalidArgument);
}
