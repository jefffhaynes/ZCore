#pragma once

#include <Streams/OutputStream.h>
#include <ICrc.h>

namespace ZCore
{

class CrcOutputStream : public OutputStream
{
public:
    constexpr CrcOutputStream(OutputStream& stream, ICrc& crc) : _stream(stream), _crc(crc)
    {
    }

    constexpr ReturnCode Write(Span<const uint8_t> data) override
    {
        auto rc = _stream.Write(data);
        CHECK_RETURN_CODE(rc);

        _crc.Update(data);

        return ReturnCode::Success;
    }

    constexpr ReturnCode Flush() override
    {
        return _stream.Flush();
    }

private:
    OutputStream& _stream;
    ICrc& _crc;
};

}
