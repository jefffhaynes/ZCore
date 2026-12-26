#pragma once

#include <stdint.h>
#include <type_traits>
#include "Span.h"

namespace ZCore
{

// After .NET's System.Security.Cryptography.CryptographicOperations.
class CryptographicOperations
{
public:
    // For MACs: SequenceEquals stops at the first difference, so its timing gives away how much of a guess was right.
    static constexpr bool FixedTimeEquals(Span<const uint8_t> left, Span<const uint8_t> right)
    {
        if(left.GetLength() != right.GetLength())
        {
            return false;
        }

        uint8_t difference = 0;

        for(uint32_t i = 0; i < left.GetLength(); i++)
        {
            uint8_t a = 0;
            uint8_t b = 0;
            left.TryGet(i, a);
            right.TryGet(i, b);

            auto next = static_cast<uint8_t>(difference | (a ^ b));

            // Volatile, or the compiler could stop at the first difference too.
            if(std::is_constant_evaluated())
            {
                difference = next;
            }
            else
            {
                static_cast<volatile uint8_t&>(difference) = next;
            }
        }

        return difference == 0;
    }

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

}
