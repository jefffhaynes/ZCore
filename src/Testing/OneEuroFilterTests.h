#pragma once

#include <limits>

#include "OneEuroFilter.h"
#include "Testing/TestSupport.h"
#include "Units/Angle.h"
#include "Units/Voltage.h"

namespace OneEuroFilterTests
{
    constexpr auto Step = TimeSpan::FromMilliseconds(10);

    template<typename T>
    constexpr T Ramp(OneEuroFilter<T>& filter, T rise)
    {
        T filtered;

        for(int i = 0; i < 20; i++)
        {
            filtered = filter.Update(rise * static_cast<float>(i), Step * i);
        }

        return filtered;
    }

    static_assert([]{
        OneEuroFilter<float> filter(1.0f, 0.5f);
        filter.Update(1, TimeSpan::Zero());
        auto bad = filter.Update(std::numeric_limits<float>::quiet_NaN(), Step);
        return bad != bad && filter.Update(1, Step * 2) == 1;
    }(), "NaN stayed in the filter");

    static_assert([]{
        OneEuroFilter<float> used(1.0f, 0.5f);
        OneEuroFilter<float> fresh(1.0f, 0.5f);
        Ramp(used, 10.0f);
        used.Reset();
        return Ramp(used, 1.0f) == Ramp(fresh, 1.0f);
    }(), "Reset kept the slope from before it");

    static_assert([]{
        OneEuroFilter<float> number(1.0f, 0.5f);
        OneEuroFilter<Angle> angle(1.0f, 0.5f);
        OneEuroFilter<Voltage> voltage(1.0f, 0.5f);
        auto expected = Ramp(number, 1.0f);
        return AreAlmostEqual(Ramp(angle, Angle::FromRadians(1)).ToRadians(), expected)
            && AreAlmostEqual(Ramp(voltage, Voltage::FromVolts(1)).ToVolts(), expected);
    }(), "A unit was filtered differently from its number");
}
