#pragma once

#include <Streams/InputStream.h>
#include <ICrc.h>

namespace ZCore
{

class CrcInputStream : public InputStream
{
public:
    constexpr CrcInputStream(InputStream& stream, ICrc& crc) : _stream(stream), _crc(crc)
    {
    }

    constexpr ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
    {
        auto rc = _stream.Read(data, read);
        CHECK_RETURN_CODE(rc);

        _crc.Update(data.Take(read));

        return ReturnCode::Success;
    }

    using InputStream::Read;

    constexpr bool IsEndOfStream() override
    {
        return _stream.IsEndOfStream();
    }

    constexpr ReturnCode GetEndOfStreamError() override
    {
        return _stream.GetEndOfStreamError();
    }

    ReturnCode WaitForData(TimeSpan timeout) const override
    {
        return _stream.WaitForData(timeout);
    }

private:
    InputStream& _stream;
    ICrc& _crc;
};

}
