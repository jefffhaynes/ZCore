#pragma once

#include "Crc.h"
#include "Streams/CrcOutputStream.h"
#include "Streams/BufferedOutputStream.h"
#include "Streams/MemoryStream.h"
#include "Streams/NullOutputStream.h"
#include "Array.h"

namespace ZCore
{

static_assert([]{
    NullOutputStream nullStream;
    Crc8<> crc;
    CrcOutputStream stream(nullStream, crc);
    Array<const uint8_t, 5> data = { (uint8_t) 0x01, (uint8_t) 0x02, (uint8_t) 0x03, (uint8_t) 0x04, (uint8_t) 0x05 };
    auto rc = stream.Write(data);
    return rc == ReturnCode::Success && crc.GetValue() == 0xBC;
}(), "CrcOutputStream failed");

static_assert([]{
    Array<uint8_t, 2> written;
    MemoryStream target(written.AsSpan());
    Array<uint8_t, 4> buffer;
    BufferedOutputStream buffered(target, buffer);
    Crc8<> crc;
    CrcOutputStream stream(buffered, crc);
    uint8_t bytes[] = { 1, 2 };

    return stream.Write(Span<const uint8_t>(bytes)) == ReturnCode::Success && written.TryCompare(1, 0)
        && stream.Flush() == ReturnCode::Success && written.TryCompare(1, 2);
}(), "CrcOutputStream didn't pass on a flush");

namespace CrcOutputStreamTests
{
    // Full the first time, as a Uart can be.
    class FullStream : public OutputStream
    {
    public:
        constexpr ReturnCode Write(Span<const uint8_t> data) override
        {
            auto wasFull = _isFull;
            _isFull = false;
            return wasFull ? ReturnCode::OutOfMemory : ReturnCode::Success;
        }

    private:
        bool _isFull = true;
    };

    static_assert([]{
        FullStream target;
        Crc8<> crc;
        CrcOutputStream stream(target, crc);
        Array<const uint8_t, 5> data = { 1, 2, 3, 4, 5 };

        return stream.Write(data) == ReturnCode::OutOfMemory && stream.Write(data) == ReturnCode::Success
            && crc.GetValue() == 0xBC;
    }(), "CrcOutputStream counted data that wasn't written");
}

}
