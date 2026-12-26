#pragma once

#include <concepts>
#include "AveragerHelper.h"
#include "CoreMath.h"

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
        // Averaged in, NaN or infinity would never leave.
        if(!CoreMath::IsFinite(value))
        {
            return value;
        }

        if(!_initialized)
        {
            _state = value;
            _initialized = true;
            return _state;
        }
        
        _state = _state + (value - _state) * _alpha;

        return _state;
    }

    constexpr T GetValue() const
    {
        return _state;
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
    T _state = T();
};