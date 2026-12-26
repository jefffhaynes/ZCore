#pragma once

#include <limits>

#include "OneEuroFilter.h"
#include "Testing/TestSupport.h"
#include "Units/Angle.h"
#include "Units/Temperature.h"
#include "Units/Voltage.h"

namespace ZCore
{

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

    // Each step here is less than a float near 1000 can hold.
    static_assert([]{
        OneEuroFilter<float> filter(0.001f, 0);
        filter.Update(1000, TimeSpan::Zero());

        for(auto i = 1; i <= 1000; i++)
        {
            filter.Update(1001, TimeSpan::FromMilliseconds(i));
        }

        return AreAlmostEqual(filter.GetValue() - 1000, 0.00626f, 0.0001f);
    }(), "OneEuroFilter stuck");

    static_assert([]{
        OneEuroFilter<float> number(1.0f, 0.5f);
        OneEuroFilter<Temperature> temperature(1.0f, 0.5f);
        return AreAlmostEqual(Ramp(temperature, Temperature::FromKelvin(1)).ToKelvin(), Ramp(number, 1.0f));
    }(), "A temperature was filtered differently from its number");
}

}
