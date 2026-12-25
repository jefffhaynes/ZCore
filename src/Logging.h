#pragma once

#include "CoreString.h"
#include "MemoryMarshal.h"
#include "Streams/StorageOutputStream.h"
#include "Streams/StorageInputStream.h"

#include "Debug.h"

// A log kept on FileSystem, which has to be mounted first. The first line written after a reset
// starts it over, so print the last run's before that.
class Logging
{
public:
    // Commits the line, so that it outlasts a reset.
    static ReturnCode WriteLine(String message)
    {
        if(message.GetLength() > UINT16_MAX)
        {
            return ReturnCode::InvalidLength;
        }

        auto length = (uint16_t) message.GetLength();
        auto lengthData = MemoryMarshal::AsBytes(length);

        auto rc = _stream.Write(lengthData);
        CHECK_RETURN_CODE(rc);

        auto messageData = message.AsConstBytes();
        rc = _stream.Write(messageData);
        CHECK_RETURN_CODE(rc);

        auto terminator = (uint16_t) 0;
        auto terminatorData = MemoryMarshal::AsBytes(terminator);

        rc = _stream.Write(terminatorData);
        CHECK_RETURN_CODE(rc);

        return _stream.Flush();
    }

    static ReturnCode PrintAll()
    {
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

    // Prints a line of any length, a part at a time.
    static ReturnCode PrintLine(StorageInputStream& stream, uint32_t length)
    {
        Array<char, 128> buffer;

        while(length > 0)
        {
            auto part = buffer.Take(length);

            auto rc = stream.Read(part.AsBytes());
            CHECK_RETURN_CODE(rc);

            rc = Debug::Write(part);
            CHECK_RETURN_CODE(rc);

            length -= part.GetLength();
        }

        return Debug::WriteLine();
    }

    static StorageOutputStream _stream;
};

inline StorageOutputStream Logging::_stream = StorageOutputStream(Logging::LogFile, FileMode::Create);
