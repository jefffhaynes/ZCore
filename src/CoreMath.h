#pragma once

#include <bit>
#include <limits>
#include <numbers>
#include <stdint.h>

namespace ZCore
{

// here because we need constexpr for unit tests
// switch to std when available

class CoreMath
{
public:
    template <typename T>
    static constexpr T Abs(T value)
    {
        return value < T() ? -value : value;
    }

    // For units and vectors as well. NaN and infinity both leave NaN when taken from themselves.
    template <typename T>
    static constexpr bool IsFinite(const T& value)
    {
        auto difference = value - value;
        return difference == decltype(difference)();
    }

    static constexpr float Exp(float x)
    {
        if (x != x)
        {
            return x;
        }

        // Past these the result doesn't fit a float.
        if (x > 88.72283f)
        {
            return std::numeric_limits<float>::infinity();
        }

        if (x < -103.98f)
        {
            return 0;
        }

        // e^x is 2^power * e^rest, with the rest small enough for the series. ln 2 is in two parts, so that taking
        // off the first is exact.
        auto power = static_cast<int32_t>(x * std::numbers::log2e_v<float> + (x < 0 ? -0.5f : 0.5f));
        auto rest = x - static_cast<float>(power) * 0.693359375f + static_cast<float>(power) * 2.12194440e-4f;

        // In two halves, as the whole power may not fit.
        auto half = power / 2;
        return (1.0f + SumExpM1(rest)) * PowerOfTwo(half) * PowerOfTwo(power - half);
    }

    // e^x - 1, without the digits that Exp(x) loses to the 1 when x is small.
    static constexpr float ExpM1(float x)
    {
        return Abs(x) < MaxSeries ? SumExpM1(x) : Exp(x) - 1.0f;
    }

    template<typename T>
    static constexpr T Clamp(T value, T min, T max)
    {
        return value < min ? min : (value > max ? max : value);
    }

    static constexpr bool IsPowerOfTwo(uint32_t value)
    {
        return value != 0 && (value & (value - 1)) == 0;
    }

private:
    // Half of ln 2, which is the most that Exp leaves.
    static constexpr float MaxSeries = 0.3466f;

    static constexpr float SumExpM1(float x)
    {
        auto sum = 1.0f;

        for (int k = 8; k > 1; --k)
        {
            sum = 1.0f + x / static_cast<float>(k) * sum;
        }

        return x * sum;
    }

    // From -126 to 127.
    static constexpr float PowerOfTwo(int32_t power)
    {
        return std::bit_cast<float>((power + 127) << 23);
    }
};

}
