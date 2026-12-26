#pragma once

#include "OutputStream.h"

namespace ZCore
{

class NullOutputStream : public OutputStream
{
public:
    constexpr ReturnCode Write(Span<const uint8_t> data) override
    {
        return ReturnCode::Success;
    }
};

}
