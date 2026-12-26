#pragma once

#include "Span.h"

namespace ZCore
{

class OutputStream
{
public:
    virtual ReturnCode Write(Span<const uint8_t> data) = 0;
    
    // A stream that wraps another flushes that one too.
    virtual constexpr ReturnCode Flush()
    {
        return ReturnCode::Success;
    }
};

}
