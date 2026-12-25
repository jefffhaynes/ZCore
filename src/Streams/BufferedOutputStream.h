#pragma once

#include "Debug.h"
#include "OutputStream.h"
#include "SpanWriter.h"

class BufferedOutputStream : public OutputStream
{
public:
    constexpr BufferedOutputStream(OutputStream& stream, Span<uint8_t> buffer) : 
        _stream(stream), _buffer(buffer), _writer(buffer)
    {
    }

    // Passes on what's buffered, without flushing the stream it goes to. A failure is only reported in the
    // debug output, so call Flush first where it matters.
    constexpr ~BufferedOutputStream()
    {
        Debug::WriteIfError(WriteBuffer());
    }

    constexpr ReturnCode Write(Span<const uint8_t> data) override
    {
        if (_buffer.IsEmpty())
        {
            return _stream.Write(data);
        }

        uint32_t offset = 0;
        auto remaining = data.GetLength();

        while (remaining > 0)
        {
            auto available = _buffer.GetLength() - _writer.GetWritten();
            auto write = std::min(remaining, available);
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
        auto rc = WriteBuffer();
        CHECK_RETURN_CODE(rc);

        return _stream.Flush();
    }

private:
    OutputStream& _stream;
    Span<uint8_t> _buffer;
    SpanWriter<uint8_t> _writer;

    constexpr ReturnCode WriteBuffer()
    {
        auto span = _writer.GetWrittenSpan();

        // Even an empty write opens a file, which starts one over that was created and closed.
        if (span.IsEmpty())
        {
            return ReturnCode::Success;
        }

        auto rc = _stream.Write(span);
        CHECK_RETURN_CODE(rc);

        _writer.Reset();

        return ReturnCode::Success;
    }
};
