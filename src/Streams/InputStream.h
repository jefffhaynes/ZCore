#pragma once

#include "Span.h"
#include "OutputStream.h"
#include "Array.h"
#include "Clock.h"

namespace ZCore
{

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

    // Success once there may be more to read. A stream that can't sleep until then only pauses.
    virtual ReturnCode WaitForData(TimeSpan timeout) const
    {
        Clock::Sleep(PollInterval);
        return ReturnCode::Success;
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

            auto left = timeout - (Clock::GetUptime() - lastRead);

            if (left < TimeSpan::Zero())
            {
                return ReturnCode::Timeout;
            }

            rc = WaitForData(left);
            CHECK_RETURN_CODE(rc);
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

            uint32_t blockRead = 0;
            auto rc = Fill(readBlock, blockRead, timeout);

            // What came before the source ended or went quiet is still passed on.
            if (blockRead > 0)
            {
                auto writeRc = stream.Write(readBlock.Take(blockRead));
                rc = rc == ReturnCode::Success ? writeRc : rc;
            }

            CHECK_RETURN_CODE(rc);

            read += blockRead;
        }

        return ReturnCode::Success;
    }

    constexpr ReturnCode Read(Span<uint8_t> data, TimeSpan timeout = DefaultTimeout)
    {
        uint32_t read = 0;
        return Fill(data, read, timeout);
    }

private:
    static constexpr TimeSpan DefaultTimeout = TimeSpan::FromSeconds(1);
    static constexpr TimeSpan PollInterval = TimeSpan::FromMicroseconds(10);

    constexpr ReturnCode Fill(Span<uint8_t> data, uint32_t& totalRead, TimeSpan timeout)
    {
        totalRead = 0;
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
                auto now = Clock::GetUptime();

                if (!waiting)
                {
                    start = now;
                    waiting = true;
                }

                auto left = timeout - (now - start);

                if (left < TimeSpan::Zero())
                {
                    return ReturnCode::Timeout;
                }

                rc = WaitForData(left);
                CHECK_RETURN_CODE(rc);
            }
        }

        return ReturnCode::Success;
    }
};

}
