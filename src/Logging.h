#pragma once

#include <optional>
#include "CoreString.h"
#include "Lock.h"
#include "MemoryMarshal.h"
#include "Mutex.h"
#include "Streams/StorageOutputStream.h"
#include "Streams/StorageInputStream.h"

#include "Debug.h"

namespace ZCore
{

// The first line written after a reset starts the log over, so print the last run's before that.
class Logging
{
public:
    static ReturnCode WriteLine(String message)
    {
        if(message.GetLength() > UINT16_MAX)
        {
            return ReturnCode::InvalidLength;
        }

        Lock lock(_mutex);

        auto rc = Append(message);

        if(rc != ReturnCode::Success)
        {
            // The next line opens it again and cuts off what there is of this one, which would hide those after it.
            _stream.reset();
        }

        return rc;
    }

    static ReturnCode PrintAll()
    {
        Lock lock(_mutex);

        bool exists;
        auto rc = FileSystem::Exists(LogFile, exists);
        CHECK_RETURN_CODE(rc);

        if(!exists)
        {
            return ReturnCode::Success;
        }

        // read through the file and print all the lines to debug
        StorageInputStream stream(LogFile, FileMode::Open);

        while(true)
        {
            uint16_t length = 0;
            uint32_t read = 0;

            rc = stream.Read(MemoryMarshal::AsBytes(length), read);
            CHECK_RETURN_CODE(rc);

            if(read == 0)
            {
                return ReturnCode::Success;
            }

            if(read < sizeof(length))
            {
                return ReturnCode::InvalidData;
            }

            rc = PrintLine(stream, length);
            CHECK_RETURN_CODE(rc);

            uint16_t terminator = 0;
            rc = stream.Read(MemoryMarshal::AsBytes(terminator));
            CHECK_RETURN_CODE(rc);
        }
    }

private:
    static constexpr StringLiteral LogFile = "/logging/log.txt";

    static ReturnCode Append(String message)
    {
        if(!_stream.has_value())
        {
            _stream.emplace(LogFile, FileMode::Open);

            auto rc = _stream->SetLength(_length);
            CHECK_RETURN_CODE(rc);
        }

        auto length = (uint16_t) message.GetLength();
        auto lengthData = MemoryMarshal::AsBytes(length);

        auto rc = _stream->Write(lengthData);
        CHECK_RETURN_CODE(rc);

        auto messageData = message.AsConstBytes();
        rc = _stream->Write(messageData);
        CHECK_RETURN_CODE(rc);

        auto terminator = (uint16_t) 0;
        auto terminatorData = MemoryMarshal::AsBytes(terminator);

        rc = _stream->Write(terminatorData);
        CHECK_RETURN_CODE(rc);

        rc = _stream->Flush();
        CHECK_RETURN_CODE(rc);

        _length += lengthData.GetLength() + messageData.GetLength() + terminatorData.GetLength();

        return ReturnCode::Success;
    }

    static ReturnCode PrintLine(StorageInputStream& stream, uint32_t length)
    {
        Array<char, 128> buffer;

        while(length > 0)
        {
            auto part = buffer.Take(length);

            auto rc = stream.Read(part.AsBytes());
            CHECK_RETURN_CODE(rc);

            // Prints on past what the debug output has no room for.
            Debug::Write(part);

            length -= part.GetLength();
        }

        Debug::WriteLine();

        return ReturnCode::Success;
    }

    static Mutex _mutex;
    static std::optional<StorageOutputStream> _stream;

    // Of the lines that were written whole.
    static uint32_t _length;
};

inline Mutex Logging::_mutex;
inline std::optional<StorageOutputStream> Logging::_stream;
inline uint32_t Logging::_length = 0;

}
