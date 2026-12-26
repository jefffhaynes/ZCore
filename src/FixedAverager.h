#pragma once

#include <concepts>
#include "AveragerHelper.h"
#include "RunningAverage.h"

namespace ZCore
{

// Not for integers, whose average would stick wherever a step is less than one.
template<typename T = float>
    requires (!std::integral<T>)
class FixedAverager
{
public:
    constexpr FixedAverager(TimeSpan updateInterval = AveragerHelper::DefaultTimeConstant, 
                            TimeSpan timeConstant = AveragerHelper::DefaultTimeConstant) : 
                            _alpha(AveragerHelper::GetAlpha(updateInterval, timeConstant))
    {
    }

    constexpr T Update(T value)
    {
        if(!AveragerHelper::CanAverage(value))
        {
            return value;
        }

        if(!_initialized)
        {
            _average.Set(value);
            _initialized = true;
            return value;
        }

        return _average.Add(value, _alpha);
    }

    constexpr T GetValue() const
    {
        return _average.GetValue();
    }

    constexpr void Reset()
    {
        _initialized = false;
    }

    constexpr void SetSmoothing(TimeSpan updateInterval, TimeSpan timeConstant)
    {
        _alpha = AveragerHelper::GetAlpha(updateInterval, timeConstant);
    }

private:
    bool _initialized = false;
    float _alpha;
    RunningAverage<T> _average;
};

}
