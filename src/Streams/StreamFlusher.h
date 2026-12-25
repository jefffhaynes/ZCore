#pragma once

#include "Debug.h"
#include "OutputStream.h"

class StreamFlusher
{
public:
    StreamFlusher(OutputStream& stream) : _stream(stream)
    {
    }

    ~StreamFlusher()
    {
        Debug::WriteIfError(_stream.Flush());
    }

private:
    OutputStream& _stream;
};
