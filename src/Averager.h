#pragma once

#include <concepts>
#include "Clock.h"
#include "AveragerHelper.h"
#include "RunningAverage.h"

namespace ZCore
{

// Not for integers, whose average would stick wherever a step is less than one.
template<typename T = float>
    requires (!std::integral<T>)
class Averager
{
public:
    constexpr Averager(TimeSpan timeConstant = AveragerHelper::DefaultTimeConstant) : _timeConstant(timeConstant)
    {
    }

    constexpr T Update(T value, TimeSpan time = Clock::GetUptime())
    {
        if(!AveragerHelper::CanAverage(value))
        {
            return value;
        }

        if(_initialized)
        {
            _average.Add(value, AveragerHelper::GetAlpha(time - _lastTime, _timeConstant));
        }
        else
        {
            _average.Set(value);
            _initialized = true;
        }

        _lastTime = time;

        return _average.GetValue();
    }

    constexpr T GetValue()
    {
        return _average.GetValue();
    }

    constexpr void SetTimeConstant(TimeSpan timeConstant)
    {
        _timeConstant = timeConstant;
    }

    constexpr TimeSpan GetTimeConstant()
    {
        return _timeConstant;
    }

    constexpr void Reset()
    {
        _initialized = false;
    }

private:
    bool _initialized = false;
    TimeSpan _timeConstant;
    TimeSpan _lastTime;
    RunningAverage<T> _average;
};

}
