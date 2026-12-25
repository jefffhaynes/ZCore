#pragma once

#include <concepts>
#include <limits>
#include <stdint.h>
#include <type_traits>
#include "Concepts.h"
#include "CoreString.h"
#include "ReturnCode.h"

class StringParser
{
public:
    // Decimal digits and nothing else, but for a '-' ahead of a signed type's. OutOfRange if the
    // number doesn't fit T.
    template<std::integral T> requires (!std::same_as<T, bool>)
    static constexpr ReturnCode Parse(String text, T& value)
    {
        using Magnitude = std::make_unsigned_t<T>;

        auto isNegative = std::is_signed_v<T> && text.StartsWith("-");
        auto digits = isNegative ? text.Substring(1) : text;

        if(digits.IsEmpty())
        {
            return ReturnCode::InvalidData;
        }

        // A signed type's lowest value is one further from zero than its highest.
        auto highest = static_cast<Magnitude>(std::numeric_limits<T>::max());
        auto limit = static_cast<Magnitude>(highest + (isNegative ? 1 : 0));
        Magnitude magnitude = 0;

        for(auto character : digits)
        {
            if(character < '0' || character > '9')
            {
                return ReturnCode::InvalidData;
            }

            auto digit = static_cast<Magnitude>(character - '0');

            if(magnitude > (limit - digit) / 10)
            {
                return ReturnCode::OutOfRange;
            }

            magnitude = static_cast<Magnitude>(magnitude * 10 + digit);
        }

        value = static_cast<T>(isNegative ? Magnitude(0) - magnitude : magnitude);

        return ReturnCode::Success;
    }

    // A number such as -12.5: decimal digits, a '-' ahead of them if it's negative, and a point if it
    // has one, which can also come first or last. Exponents, NaN and infinity aren't numbers here.
    // OutOfRange if the whole part doesn't fit 64 bits.
    //
    // The value is the nearest that T has, or sometimes, for a number of 16 digits or more, the one
    // beside it. Digits past the 22nd after the point make no difference.
    template<std::floating_point T> requires (!std::same_as<T, long double>)
    static constexpr ReturnCode Parse(String text, T& value)
    {
        // The highest power of ten that a double holds exactly.
        constexpr double MaxScale = 1e22;

        // The most that another digit always fits after.
        constexpr uint64_t MaxDigits = (std::numeric_limits<uint64_t>::max() - 9) / 10;

        auto isNegative = text.StartsWith("-");
        auto number = text.Substring(isNegative ? 1 : 0);

        auto point = number.IndexOf('.');
        auto whole = point < 0 ? number : String(number.Take(static_cast<uint32_t>(point)));
        auto fraction = point < 0 ? String() : number.Substring(static_cast<uint32_t>(point) + 1);

        if(whole.IsEmpty() && fraction.IsEmpty())
        {
            return ReturnCode::InvalidData;
        }

        // The number is `digits` / `scale`.
        uint64_t digits = 0;
        double scale = 1;

        if(!whole.IsEmpty())
        {
            auto rc = Parse(whole, digits);
            CHECK_RETURN_CODE(rc);
        }

        for(auto character : fraction)
        {
            if(character < '0' || character > '9')
            {
                return ReturnCode::InvalidData;
            }

            // Once there are too many digits for `digits`, the rest are too small to matter.
            if(digits <= MaxDigits && scale < MaxScale)
            {
                digits = digits * 10 + static_cast<uint32_t>(character - '0');
                scale *= 10;
            }
        }

        auto magnitude = static_cast<double>(digits) / scale;

        value = static_cast<T>(isNegative ? -magnitude : magnitude);

        return ReturnCode::Success;
    }

    template<Arithmetic T> requires (!std::same_as<T, bool> && !std::same_as<T, long double>)
    static constexpr bool TryParse(String text, T& value)
    {
        return Parse(text, value) == ReturnCode::Success;
    }
};
