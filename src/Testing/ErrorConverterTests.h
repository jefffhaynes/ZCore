#pragma once

#include "ErrorConverter.h"

namespace ErrorConverterTests
{
    static_assert(ErrorConverter::Convert(0) == ReturnCode::Success);
    static_assert(ErrorConverter::Convert(5) == ReturnCode::Success, "a count isn't an error");

    static_assert(ErrorConverter::Convert(-EIO) == ReturnCode::IoError);
    static_assert(ErrorConverter::Convert(-ENOENT) == ReturnCode::NotFound);
    static_assert(ErrorConverter::Convert(-ENODEV) == ReturnCode::NotFound);
    static_assert(ErrorConverter::Convert(-ENXIO) == ReturnCode::NotFound);
    static_assert(ErrorConverter::Convert(-EBUSY) == ReturnCode::Busy);
    static_assert(ErrorConverter::Convert(-EAGAIN) == ReturnCode::Busy, "a driver's EAGAIN means to try again");
    static_assert(ErrorConverter::Convert(-EADDRINUSE) == ReturnCode::Busy);
    static_assert(ErrorConverter::Convert(-ETIMEDOUT) == ReturnCode::Timeout);
    static_assert(ErrorConverter::Convert(-EINVAL) == ReturnCode::InvalidArgument);
    static_assert(ErrorConverter::Convert(-EMSGSIZE) == ReturnCode::InvalidLength);
    static_assert(ErrorConverter::Convert(-ENAMETOOLONG) == ReturnCode::InvalidLength);
    static_assert(ErrorConverter::Convert(-EBADMSG) == ReturnCode::InvalidData);
    static_assert(ErrorConverter::Convert(-ENOMEM) == ReturnCode::OutOfMemory);
    static_assert(ErrorConverter::Convert(-ENOBUFS) == ReturnCode::OutOfMemory);
    static_assert(ErrorConverter::Convert(-ENFILE) == ReturnCode::OutOfMemory);
    static_assert(ErrorConverter::Convert(-EMFILE) == ReturnCode::OutOfMemory);
    static_assert(ErrorConverter::Convert(-ENOSPC) == ReturnCode::NoSpace);
    static_assert(ErrorConverter::Convert(-ENOTSUP) == ReturnCode::NotSupported);
    static_assert(ErrorConverter::Convert(-ENOSYS) == ReturnCode::NotSupported);
    static_assert(ErrorConverter::Convert(-ECONNRESET) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-ECONNREFUSED) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-ECONNABORTED) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-EHOSTUNREACH) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-ENETUNREACH) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-ENETDOWN) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-ENETRESET) == ReturnCode::Disconnected);
    static_assert(ErrorConverter::Convert(-EPERM) == ReturnCode::InvalidOperation);

    static_assert(ErrorConverter::ConvertWait(0) == ReturnCode::Success);
    static_assert(ErrorConverter::ConvertWait(-EAGAIN) == ReturnCode::Timeout);
    static_assert(ErrorConverter::ConvertWait(-EBUSY) == ReturnCode::Timeout);
    static_assert(ErrorConverter::ConvertWait(-ENOMSG) == ReturnCode::Timeout);
    static_assert(ErrorConverter::ConvertWait(-EINVAL) == ReturnCode::InvalidArgument);

    enum LibraryError
    {
        LibraryFailed = 1
    };

    static_assert(![](auto err) { return requires { ErrorConverter::Convert(err); }; }(LibraryFailed),
        "another library's error is taken for a count");
}
