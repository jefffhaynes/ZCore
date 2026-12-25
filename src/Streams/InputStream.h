#pragma once

#include "Span.h"
#include "OutputStream.h"
#include "Array.h"
#include "Clock.h"

class InputStream
{
public:
    virtual ReturnCode Read(Span<uint8_t> data, uint32_t& read) = 0;

    // A live source such as a UART never ends: nothing read means nothing yet.
    virtual constexpr bool IsEndOfStream()
    {
        return false;
    }

    // What a timed read returns when the stream ends before filling it.
    virtual constexpr ReturnCode GetEndOfStreamError()
    {
        return ReturnCode::InvalidLength;
    }

    // From a live source this always returns Timeout, once nothing has arrived for that long.
    ReturnCode CopyTo(OutputStream& stream, TimeSpan timeout = DefaultTimeout)
    {
        Array<uint8_t, 128> block;
        auto lastRead = Clock::GetUptime();

        while (true)
        {
            uint32_t read = 0;
            auto rc = Read(block, read);
            CHECK_RETURN_CODE(rc);

            if (read > 0)
            {
                rc = stream.Write(block.Take(read));
                CHECK_RETURN_CODE(rc);

                lastRead = Clock::GetUptime();
                continue;
            }

            if (IsEndOfStream())
            {
                return ReturnCode::Success;
            }

            if (Clock::GetUptime() - lastRead > timeout)
            {
                return ReturnCode::Timeout;
            }

            Clock::Sleep(PollInterval);
        }
    }

    ReturnCode CopyTo(OutputStream& stream, uint32_t length, TimeSpan timeout = DefaultTimeout)
    {
        Array<uint8_t, 128> block;
        uint32_t read = 0;

        while(read < length)
        {
            auto remaining = length - read;
            auto readLength = remaining < block.GetLength() ? remaining : block.GetLength();
            auto readBlock = block.Take(readLength);

            auto rc = Read(readBlock, timeout);
            CHECK_RETURN_CODE(rc);

            rc = stream.Write(readBlock);
            CHECK_RETURN_CODE(rc);

            read += readBlock.GetLength();
        }

        return ReturnCode::Success;
    }

    constexpr ReturnCode Read(Span<uint8_t> data, TimeSpan timeout = DefaultTimeout)
    {
        uint32_t totalRead = 0;
        bool waiting = false;
        auto start = TimeSpan::Zero();

        while (totalRead < data.GetLength())
        {
            auto remainder = data.Skip(totalRead);

            uint32_t read = 0;
            auto rc = Read(remainder, read);
            CHECK_RETURN_CODE(rc);

            totalRead += read;

            if (totalRead < data.GetLength())
            {
                if (IsEndOfStream())
                {
                    return GetEndOfStreamError();
                }

                // The clock is read only when waiting, so reads that don't wait stay constexpr.
                if (!waiting)
                {
                    start = Clock::GetUptime();
                    waiting = true;
                }
                else if (Clock::GetUptime() - start > timeout)
                {
                    return ReturnCode::Timeout;
                }

                Clock::Sleep(PollInterval);
            }
        }

        return ReturnCode::Success;
    }

private:
    static constexpr TimeSpan DefaultTimeout = TimeSpan::FromSeconds(1);
    static constexpr TimeSpan PollInterval = TimeSpan::FromMicroseconds(10);
};
