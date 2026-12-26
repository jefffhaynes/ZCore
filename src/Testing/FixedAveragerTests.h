#pragma once

#include "FixedAverager.h"
#include "Testing/TestSupport.h"
#include "Vector3.h"

namespace ZCore
{

constexpr auto fa_delta = []{
    FixedAverager<> averager;
    averager.Update(0);
    auto value = averager.Update(1);
    return CoreMath::Abs(value - 0.632120559f);
}();

static_assert(fa_delta < 0.00001f, "FixedAverager failed");



constexpr auto fa_delta2 = []{
    FixedAverager<> averager(TimeSpan::FromMilliseconds(1000), TimeSpan::FromSeconds(2));
    averager.Update(0);
    auto value = averager.Update(1);
    return CoreMath::Abs(value - 0.39346934f);
}();

static_assert(fa_delta2 < 0.00001f, "FixedAverager failed");

namespace FixedAveragerTests
{
    constexpr auto NotANumber = std::numeric_limits<float>::quiet_NaN();

    static_assert([]{
        FixedAverager<> averager;
        averager.Update(NotANumber);
        averager.Update(1);
        auto bad = averager.Update(NotANumber);
        return bad != bad && averager.Update(1) == 1;
    }(), "NaN stayed in the average");

    static_assert([]{
        FixedAverager<Vector3<float>> averager;
        averager.Update({ 0, 0, 0 });
        auto value = averager.Update({ 1, 2, 0 });
        return AreAlmostEqual(value.X, 0.632120559f) && AreAlmostEqual(value.Y, 1.264241118f) && value.Z == 0;
    }(), "FixedAverager failed for a vector");

    // Each step here is less than a float near 1000 can hold.
    static_assert([]{
        FixedAverager<> averager(TimeSpan::FromMilliseconds(1), TimeSpan::FromSeconds(100));
        averager.Update(1000);

        for(auto i = 0; i < 1000; i++)
        {
            averager.Update(1001);
        }

        return AreAlmostEqual(averager.GetValue() - 1000, 0.00995f, 0.0001f);
    }(), "FixedAverager stuck");
}

}
