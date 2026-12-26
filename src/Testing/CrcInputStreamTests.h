#pragma once

#include "Crc.h"
#include "Streams/CrcInputStream.h"
#include "Streams/MemoryStream.h"

namespace ZCore
{

static_assert([]{
    Array<uint8_t, 5> testArray = { (uint8_t) 0x01, (uint8_t) 0x02, (uint8_t) 0x03, (uint8_t) 0x04, (uint8_t) 0x05 };
    MemoryStream testStream(testArray.AsSpan());
    Crc8<> crc;
    CrcInputStream stream(testStream, crc);

    Array<uint8_t, 5> data;
    uint32_t read;
    auto rc = stream.Read(data, read);
    return rc == ReturnCode::Success && crc.GetValue() == 0xBC;
}(), "CrcInputStream failed");

namespace CrcInputStreamTests
{
    // Fails, having claimed to read something.
    class FailingStream : public InputStream
    {
    public:
        constexpr ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
        {
            read = data.GetLength();
            return ReturnCode::Busy;
        }
    };

    static_assert([]{
        FailingStream source;
        Crc8<> crc;
        auto initial = crc.GetValue();
        CrcInputStream stream(source, crc);
        uint8_t data[] = { 1, 2 };
        uint32_t read = 0;

        return stream.Read(Span<uint8_t>(data), read) == ReturnCode::Busy && crc.GetValue() == initial;
    }(), "CrcInputStream counted a read that failed");
}

}
