#pragma once

#include "Streams/BufferedOutputStream.h"
#include "Streams/NullOutputStream.h"
#include "Streams/MemoryStream.h"
#include "Streams/StreamWriter.h"
#include "Array.h"

namespace ZCore
{

static_assert([]{
    NullOutputStream nullStream;
    Array<uint8_t, 10> buffer;
    BufferedOutputStream stream(nullStream, buffer);
    StreamWriter writer(stream);
    auto rc = writer.Write(5);
    return rc == ReturnCode::Success;
}(), "BufferedOutputStream failed");

static_assert([]{
    Array<uint8_t, 3> data;
    MemoryStream target(data.AsSpan());
    BufferedOutputStream stream(target, Span<uint8_t>());
    uint8_t bytes[] = { 1, 2, 3 };
    return stream.Write(Span<const uint8_t>(bytes)) == ReturnCode::Success && data[0] == 1 && data[2] == 3;
}(), "BufferedOutputStream failed with no buffer");

namespace BufferedOutputStreamTests
{
    class CountingStream : public OutputStream
    {
    public:
        uint32_t Writes = 0;
        uint32_t Flushes = 0;

        constexpr ReturnCode Write(Span<const uint8_t> data) override
        {
            Writes++;
            return ReturnCode::Success;
        }

        constexpr ReturnCode Flush() override
        {
            Flushes++;
            return ReturnCode::Success;
        }
    };

    // Takes all it's given, and reports an error the first time even so.
    class FailingStream : public CountingStream
    {
    public:
        constexpr ReturnCode Write(Span<const uint8_t> data) override
        {
            auto rc = CountingStream::Write(data);
            CHECK_RETURN_CODE(rc);

            return Writes == 1 ? ReturnCode::IoError : ReturnCode::Success;
        }
    };

    static_assert([]{
        FailingStream target;

        {
            Array<uint8_t, 4> buffer;
            BufferedOutputStream stream(target, buffer);
            StreamWriter writer(stream);

            if (writer.Write(uint32_t{1}) != ReturnCode::IoError || writer.Write(uint32_t{2}) != ReturnCode::IoError
                || stream.Flush() != ReturnCode::IoError)
            {
                return false;
            }
        }

        return target.Writes == 1 && target.Flushes == 0;
    }(), "BufferedOutputStream wrote again after a write that failed");

    static_assert([]{
        CountingStream target;
        Array<uint8_t, 4> buffer;
        BufferedOutputStream stream(target, buffer);
        StreamWriter writer(stream);

        return writer.Write(uint16_t{1}) == ReturnCode::Success && target.Writes == 0
            && stream.Flush() == ReturnCode::Success && target.Writes == 1 && target.Flushes == 1;
    }(), "BufferedOutputStream didn't pass on a flush");

    static_assert([]{
        CountingStream target;
        Array<uint8_t, 4> buffer;
        BufferedOutputStream stream(target, buffer);
        StreamWriter writer(stream);

        return writer.Write(uint32_t{1}) == ReturnCode::Success && target.Writes == 1 && target.Flushes == 0;
    }(), "BufferedOutputStream flushed its target when only its buffer was full");

    static_assert([]{
        CountingStream target;

        {
            Array<uint8_t, 4> buffer;
            BufferedOutputStream stream(target, buffer);
        }

        return target.Writes == 0;
    }(), "BufferedOutputStream wrote with nothing buffered");

    static_assert([]{
        CountingStream target;

        {
            Array<uint8_t, 4> buffer;
            BufferedOutputStream stream(target, buffer);
            StreamWriter writer(stream);

            if (writer.Write(uint16_t{1}) != ReturnCode::Success || target.Writes != 0)
            {
                return false;
            }
        }

        return target.Writes == 1 && target.Flushes == 0;
    }(), "BufferedOutputStream didn't pass on what it held when it was destroyed");
}

}
