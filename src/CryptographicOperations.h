#pragma once

#include <stdint.h>
#include <type_traits>
#include "Span.h"

// After .NET's System.Security.Cryptography.CryptographicOperations.
class CryptographicOperations
{
public:
    // For keys: the compiler drops a Fill of memory that nothing reads again.
    static constexpr void ZeroMemory(Span<uint8_t> data)
    {
        for(auto& value : data)
        {
            if(std::is_constant_evaluated())
            {
                value = 0;
            }
            else
            {
                static_cast<volatile uint8_t&>(value) = 0;
            }
        }
    }
};
