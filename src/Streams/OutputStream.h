#pragma once

#include "Span.h"

class OutputStream
{
public:
    virtual ReturnCode Write(Span<const uint8_t> data) = 0;
    
    // Passes on anything held back, and commits it where that means something. A stream that wraps
    // another flushes that one too.
    virtual constexpr ReturnCode Flush()
    {
        return ReturnCode::Success;
    }
};