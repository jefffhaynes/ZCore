#pragma once

#include "Debug.h"
#include "OutputStream.h"

// A failure to flush is only reported in the debug output, as a destructor can't return it.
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
