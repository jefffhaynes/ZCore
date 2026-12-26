#pragma once

#include <stdint.h>
#include <algorithm>
#include <cmath>
#include <concepts>
#include <limits>
#include "Difference.h"
#include "VectorScalar.h"

namespace ZCore
{

template<typename T = float>
class Range
{
public:
    constexpr Range(T min, T max) : _min(min), _max(max)
    {
    }

    constexpr Range() : Range(T(), T())
    {
    }

    constexpr T Min() const
    {
        return _min;
    }

    constexpr T Max() const
    {
        return _max;
    }

    constexpr T Center() const
    {
        return (_min + _max) / 2;
    }

    constexpr auto Size() const
    {
        return static_cast<Difference<T>>(_max - _min);
    }
    
    constexpr Range Reverse() const
    {
        return Range(_max, _min);
    }

    constexpr T Clamp(T value) const
    {
        // Negated, so that NaN becomes the lower end instead of passing through.
        if(!(value >= GetLow()))
        {
            return GetLow();
        }

        if(!(value <= GetHigh()))
        {
            return GetHigh();
        }

        return value;
    }

    constexpr bool Contains(T value) const
    {
        return value >= GetLow() && value <= GetHigh();
    }

    template<typename TRange>
    constexpr TRange ScaleTo(const Range<TRange>& range, T value) const
    {
        auto normalized = (value - Min()) * range.Size();
        return static_cast<TRange>(normalized / Size() + range.Min());
    }

    template<typename TRange>
    constexpr TRange ScaleToFloor(const Range<TRange>& range, T value) const
    {
        if constexpr(std::integral<T> && std::integral<TRange>)
        {
            return static_cast<TRange>(Divide(range, value).Floor + range.Min());
        }

        auto normalized = (value + GetTolerance(range) - Min()) * range.Size();
        auto floor = std::floor(normalized / Size() + range.Min());
        return static_cast<TRange>(floor);
    }

    template<typename TRange>
    constexpr TRange ScaleToCeiling(const Range<TRange>& range, T value) const
    {
        if constexpr(std::integral<T> && std::integral<TRange>)
        {
            return static_cast<TRange>(Divide(range, value).Ceiling + range.Min());
        }

        auto normalized = (value - GetTolerance(range) - Min()) * range.Size();
        auto ceil = std::ceil(normalized / Size() + range.Min());
        return static_cast<TRange>(ceil);
    }

    static const Range<T> ZeroToOne;
    static const Range<T> NegativeOneToOne;

private:
    T _min;
    T _max;

    struct Quotient
    {
        int64_t Floor;
        int64_t Ceiling;
    };

    // The ends in order, as Reverse() swaps them.
    constexpr T GetLow() const
    {
        return _max < _min ? _max : _min;
    }

    constexpr T GetHigh() const
    {
        return _max < _min ? _min : _max;
    }

    // How far rounding may have moved a value that ScaleTo put on one of `range`'s steps. Adding it moves the result up.
    template<typename TRange>
    constexpr auto GetTolerance(const Range<TRange>& range) const
    {
        if constexpr(std::integral<T>)
        {
            return Difference<T>();
        }
        else
        {
            auto largest = std::max({ GetHigh() - GetLow(), GetHigh() - T(), T() - GetLow() });
            auto tolerance = largest * std::numeric_limits<typename VectorScalar<T>::Type>::epsilon();
            auto isReversed = (_max < _min) != (range.Max() < range.Min());

            return isReversed ? Difference<T>() - tolerance : tolerance;
        }
    }

    // Where `value` falls in `range`, less its start. It's in 64 bits, as the product may not fit T.
    template<typename TRange>
    constexpr Quotient Divide(const Range<TRange>& range, T value) const
    {
        auto product = (static_cast<int64_t>(value) - static_cast<int64_t>(_min))
            * (static_cast<int64_t>(range.Max()) - static_cast<int64_t>(range.Min()));
        auto size = static_cast<int64_t>(_max) - static_cast<int64_t>(_min);

        auto quotient = product / size;
        auto isExact = product % size == 0;
        auto isPositive = (product < 0) == (size < 0);

        return { quotient - (isExact || isPositive ? 0 : 1), quotient + (isExact || !isPositive ? 0 : 1) };
    }
};

template<typename T>
constexpr Range<T> Range<T>::ZeroToOne = Range<T>(0, 1);

template<typename T>
constexpr Range<T> Range<T>::NegativeOneToOne = Range<T>(-1, 1);

}
