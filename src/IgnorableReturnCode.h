#pragma once

#include "ReturnCode.h"

namespace ZCore
{

// A ReturnCode the compiler lets a caller drop, for calls whose failure seldom matters, such as debug output.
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

}
