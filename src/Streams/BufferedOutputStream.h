#pragma once

#include "Debug.h"
#include "OutputStream.h"
#include "SpanWriter.h"

namespace ZCore
{

// A write that fails loses what was in the buffer, as part of it may have been written. Every write and flush after it
// gives the same error.
class BufferedOutputStream : public OutputStream
{
public:
    constexpr BufferedOutputStream(OutputStream& stream, Span<uint8_t> buffer) : 
        _stream(stream), _buffer(buffer), _writer(buffer)
    {
    }

    BufferedOutputStream(const BufferedOutputStream&) = delete;
    BufferedOutputStream& operator=(const BufferedOutputStream&) = delete;
    BufferedOutputStream(BufferedOutputStream&&) = delete;
    BufferedOutputStream& operator=(BufferedOutputStream&&) = delete;

    // A failure is only reported in the debug output, so call Flush first where it matters.
    constexpr ~BufferedOutputStream()
    {
        Debug::WriteIfError(WriteBuffer());
    }

    constexpr ReturnCode Write(Span<const uint8_t> data) override
    {
        CHECK_RETURN_CODE(_error);

        if (_buffer.IsEmpty())
        {
            return _stream.Write(data);
        }

        uint32_t offset = 0;
        auto remaining = data.GetLength();

        while (remaining > 0)
        {
            auto write = std::min(remaining, _writer.GetRemaining());
            auto block = data.Skip(offset).Take(write);
            auto rc = _writer.Write(block);
            CHECK_RETURN_CODE(rc);

            offset += write;
            remaining -= write;

            if (_writer.IsFull())
            {
                rc = WriteBuffer();
                CHECK_RETURN_CODE(rc);
            }
        }

        return ReturnCode::Success;
    }

    constexpr ReturnCode Flush() override
    {
        CHECK_RETURN_CODE(_error);

        auto rc = WriteBuffer();
        CHECK_RETURN_CODE(rc);

        return _stream.Flush();
    }

private:
    OutputStream& _stream;
    Span<uint8_t> _buffer;
    SpanWriter<uint8_t> _writer;
    ReturnCode _error = ReturnCode::Success;

    constexpr ReturnCode WriteBuffer()
    {
        auto span = _writer.GetWrittenSpan();

        // Even an empty write opens a file, or fails on one that's been closed.
        if (span.IsEmpty())
        {
            return ReturnCode::Success;
        }

        _error = _stream.Write(span);
        _writer.Reset();

        return _error;
    }
};

}
