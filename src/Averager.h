#pragma once

#include <concepts>
#include "Clock.h"
#include "AveragerHelper.h"
#include "CoreMath.h"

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
        // Averaged in, NaN or infinity would never leave.
        if(!CoreMath::IsFinite(value))
        {
            return value;
        }

        auto alpha = GetAlpha(time);
        _state = _state + (value - _state) * alpha;

        _lastTime = time;

        return _state;
    }

    constexpr T GetValue()
    {
        return _state;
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
    T _state = T();

    constexpr float GetAlpha(TimeSpan time)
    {
        if(!_initialized)
        {
            _initialized = true;
            return 1;
        }

        auto delta = time - _lastTime;
        return AveragerHelper::GetAlpha(delta, _timeConstant);
    }
};