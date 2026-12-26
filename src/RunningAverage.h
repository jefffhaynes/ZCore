#pragma once

#include "Difference.h"

namespace ZCore
{

// What rounding takes off each step is added to the next, as an average would stick wherever a step rounds to nothing.
template<typename T>
class RunningAverage
{
public:
    constexpr void Set(T value)
    {
        _value = value;
        _remainder = Difference<T>();
    }

    constexpr T Add(T value, float weight)
    {
        Difference<T> step = (value - _value) * weight + _remainder;
        auto next = _value + step;

        _remainder = step - (next - _value);
        _value = next;

        return _value;
    }

    constexpr T GetValue() const
    {
        return _value;
    }

private:
    T _value = T();
    Difference<T> _remainder = Difference<T>();
};

}
