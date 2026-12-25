#pragma once

#include "ReturnCode.h"

// What a call returns where a failure seldom matters, such as writing debug output. It converts to and from
// a ReturnCode, but the compiler doesn't warn when it's dropped.
class IgnorableReturnCode
{
public:
    constexpr IgnorableReturnCode(ReturnCode code) : _code(code)
    {
    }

    constexpr operator ReturnCode() const
    {
        return _code;
    }

private:
    ReturnCode _code;
};
