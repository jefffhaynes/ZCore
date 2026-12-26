#pragma once

#include "InputStream.h"

namespace ZCore
{

class NullInputStream : public InputStream
{
public:
    constexpr ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
    {
        read = 0;
        return ReturnCode::Success;
    }

    using InputStream::Read;

    constexpr bool IsEndOfStream() override
    {
        return true;
    }
};

}
