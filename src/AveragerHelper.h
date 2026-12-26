#pragma once

#include <concepts>
#include "TimeSpan.h"
#include "CoreMath.h"

class AveragerHelper
{
public:
    static constexpr TimeSpan DefaultTimeConstant = TimeSpan::FromSeconds(1);
    
    // NaN and infinity would never leave an average. A type without == can't be checked for them.
    template<typename T>
    static constexpr bool CanAverage(const T& value)
    {
        if constexpr(std::equality_comparable<T>)
        {
            return CoreMath::IsFinite(value);
        }
        else
        {
            return true;
        }
    }

    static constexpr float GetAlpha(TimeSpan timeInterval, TimeSpan timeConstant)
    {
        if (timeInterval < TimeSpan::Zero())
        {
            timeInterval = TimeSpan::Zero();
        }

        if (timeConstant == TimeSpan::Zero())
        {
            // zero time constant means instant change
            return 1;
        }

        auto exponent = -timeInterval / timeConstant;
        return 1 - CoreMath::Exp(exponent);
    }
};
