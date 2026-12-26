#pragma once

#include <type_traits>

namespace ZCore
{

class Flags
{
public:
    // Where `flag` combines several, all of them have to be set.
    template<typename T>
    static constexpr bool HasFlag(T flags, T flag)
    {
        using UT = std::underlying_type_t<T>;
        return (static_cast<UT>(flags) & static_cast<UT>(flag)) == static_cast<UT>(flag);
    }

    template<typename T>
    static constexpr bool HasAnyFlag(T flags, T any)
    {
        using UT = std::underlying_type_t<T>;
        return (static_cast<UT>(flags) & static_cast<UT>(any)) != 0;
    }

    template<typename T>
    static constexpr T Combine(T a, T b)
    {
        using UT = std::underlying_type_t<T>;
        return static_cast<T>(static_cast<UT>(a) | static_cast<UT>(b));
    }
};

}
