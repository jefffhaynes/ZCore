#pragma once

#include <stdint.h>
#include "CoreString.h"
#include "Span.h"

namespace ZCore
{

class Utf8
{
public:
    // Control characters are valid, and so is a null.
    static constexpr bool IsValid(String text)
    {
        return IsWellFormed<char>(text);
    }

    static constexpr bool IsValid(Span<const uint8_t> text)
    {
        return IsWellFormed(text);
    }

private:
    static constexpr uint8_t LowestContinuation = 0x80;
    static constexpr uint8_t HighestContinuation = 0xBF;

    // Table 3-7 of the Unicode Standard. After some first bytes, the second has a narrower range, which leaves out
    // characters in more bytes than they need, surrogates, and anything above U+10FFFF.
    template<typename T>
    static constexpr bool IsWellFormed(Span<const T> text)
    {
        uint32_t remaining = 0;
        uint8_t lowest = LowestContinuation;
        uint8_t highest = HighestContinuation;

        for(auto item : text)
        {
            auto value = static_cast<uint8_t>(item);

            if(remaining > 0)
            {
                if(value < lowest || value > highest)
                {
                    return false;
                }

                lowest = LowestContinuation;
                highest = HighestContinuation;
                remaining--;
            }
            else if(value >= 0x80)
            {
                if(value < 0xC2 || value > 0xF4)
                {
                    return false;
                }

                remaining = value < 0xE0 ? 1 : value < 0xF0 ? 2 : 3;

                switch(value)
                {
                    case 0xE0: lowest = 0xA0; break;
                    case 0xED: highest = 0x9F; break;
                    case 0xF0: lowest = 0x90; break;
                    case 0xF4: highest = 0x8F; break;
                }
            }
        }

        return remaining == 0;
    }
};

}
