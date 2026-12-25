#pragma once

#include "Array.h"
#include "CoreString.h"
#include "ReturnCode.h"

// A path as Zephyr's file APIs take it: null-terminated, which a String needn't be.
class FilePath
{
public:
    static constexpr uint32_t MaxLength = 127;

    // InvalidLength if the path is longer than MaxLength.
    constexpr ReturnCode Set(String path)
    {
        // A String made from a character buffer runs on past the text in it.
        auto end = path.IndexOf('\0');
        auto text = path.Take(end < 0 ? path.GetLength() : static_cast<uint32_t>(end));

        if(text.GetLength() > MaxLength)
        {
            return ReturnCode::InvalidLength;
        }

        auto rc = text.CopyTo(_text.AsSpan());
        CHECK_RETURN_CODE(rc);

        return _text.Set(text.GetLength(), '\0');
    }

    constexpr const char* GetData() const
    {
        return _text.GetData();
    }

private:
    Array<char, MaxLength + 1> _text;
};
