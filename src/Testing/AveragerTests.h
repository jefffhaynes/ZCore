#pragma once

#include "Averager.h"
#include "Testing/TestSupport.h"
#include "Units/Temperature.h"
#include "Vector3.h"

namespace ZCore
{

// initialization test
static_assert([]{
    Averager<float> averager;
    auto value = averager.Update(5, TimeSpan::FromMilliseconds(100));
    return value == 5;
}(), "Averager failed");

// Compare with CoreMath::Abs: an unqualified abs() can resolve to C's int abs(int), which truncates to 0.
static_assert([]{
    Averager<float> averager;
    averager.Update(0, TimeSpan::FromMilliseconds(0));
    auto value = averager.Update(1, TimeSpan::FromMilliseconds(100));
    return AreAlmostEqual(value, 0.095162582f, 0.001f);
}(), "Averager failed");

static_assert([]{
    Averager<float> averager;
    averager.Update(0, TimeSpan::FromMilliseconds(0));
    auto value = averager.Update(1, TimeSpan::FromMilliseconds(200));
    return AreAlmostEqual(value, 0.181269247f, 0.001f);
}(), "Averager failed");

static_assert([]{
    Averager<float> averager(TimeSpan::FromSeconds(10));
    averager.Update(0, TimeSpan::FromMilliseconds(0));
    auto value = averager.Update(1, TimeSpan::FromMilliseconds(200));
    return AreAlmostEqual(value, 0.019801327f, 0.001f);
}(), "Averager failed");

static_assert([]{
    Averager<TimeSpan> averager(TimeSpan::FromSeconds(10));
    averager.Update(TimeSpan::Zero(), TimeSpan::FromMilliseconds(0));
    auto value = averager.Update(TimeSpan::FromSeconds(1), TimeSpan::FromMilliseconds(200));
    return CoreMath::Abs(value - TimeSpan::FromSeconds(0.019801327)) < TimeSpan::FromSeconds(0.001);
}(), "Averager failed");

constexpr auto delta = []{
    Averager<float> averager;
    averager.Update(0, TimeSpan::FromMilliseconds(0));
    averager.Update(1, TimeSpan::FromMilliseconds(100));
    auto value = averager.Update(2, TimeSpan::FromMilliseconds(200));
    return value - 0.276431829f;
}();

static_assert(CoreMath::Abs(delta) < 0.00001f, "Averager failed");

constexpr auto delta2 = []{
    Averager<float> averager(TimeSpan::FromMilliseconds(10));
    averager.Update(0, TimeSpan::Zero());
    return averager.Update(1, TimeSpan::FromMilliseconds(400));
}();

static_assert(delta2 == 1.0f, "Averager failed");

// no time lapsed
constexpr auto delta3 = []{
    Averager<float> averager(TimeSpan::FromMilliseconds(10));
    averager.Update(0, TimeSpan::Zero());
    return averager.Update(1, TimeSpan::Zero());
}();

static_assert(delta3 == 0.0f, "Averager failed");


// tau zero
constexpr auto delta4 = []{
    Averager<float> averager(TimeSpan::Zero());
    averager.Update(0, TimeSpan::Zero());
    return averager.Update(1, TimeSpan::FromMilliseconds(100));
}();

static_assert(delta4 == 1.0f, "Averager failed");

// assignment test
static_assert([]{
    Averager<TimeSpan> averager;
    averager = Averager<TimeSpan>(TimeSpan::FromSeconds(10));
    averager.Update(TimeSpan::Zero(), TimeSpan::FromMilliseconds(0));
    auto value = averager.Update(TimeSpan::FromSeconds(1), TimeSpan::FromMilliseconds(200));
    return CoreMath::Abs(value - TimeSpan::FromSeconds(0.019801327)) < TimeSpan::FromSeconds(0.001);
}(), "Averager failed");


constexpr auto delta5 = []{
    Averager<float> averager;
    averager.Update(0, TimeSpan::Zero());
    return averager.Update(1, TimeSpan::FromMilliseconds(500));
}();

static_assert(delta5 == 0.39346934f, "Averager failed");

namespace AveragerTests
{
    constexpr auto NotANumber = std::numeric_limits<float>::quiet_NaN();

    static_assert([]{
        Averager<float> averager;
        averager.Update(1, TimeSpan::FromMilliseconds(0));
        auto bad = averager.Update(NotANumber, TimeSpan::FromMilliseconds(100));
        return bad != bad && averager.Update(1, TimeSpan::FromMilliseconds(200)) == 1;
    }(), "NaN stayed in the average");

    static_assert([]{
        Averager<float> averager;
        averager.Update(NotANumber, TimeSpan::FromMilliseconds(0));
        return averager.Update(5, TimeSpan::FromMilliseconds(100)) == 5;
    }(), "NaN started the average");

    struct Uncomparable
    {
        float Value = 0;

        constexpr Uncomparable operator+(Uncomparable other) const { return { Value + other.Value }; }
        constexpr Uncomparable operator-(Uncomparable other) const { return { Value - other.Value }; }
        constexpr Uncomparable operator*(float scale) const { return { Value * scale }; }
    };

    static_assert([]{
        Averager<Uncomparable> averager;
        return averager.Update({ 5 }, TimeSpan::FromMilliseconds(100)).Value == 5;
    }(), "Averager needs its type to have ==");

    // Each step here is less than a float near 1000 can hold.
    static_assert([]{
        Averager<float> averager(TimeSpan::FromSeconds(100));
        averager.Update(1000, TimeSpan::Zero());
        float value = 0;

        for(auto i = 1; i <= 1000; i++)
        {
            value = averager.Update(1001, TimeSpan::FromMilliseconds(i));
        }

        return AreAlmostEqual(value - 1000, 0.00995f, 0.0001f);
    }(), "Averager stuck");

    static_assert([]{
        Averager<float> averager;
        averager.Update(0, TimeSpan::Zero());
        return AreAlmostEqual(averager.Update(1, TimeSpan::FromSeconds(4)), 0.98168436f, 0.000001f);
    }(), "Averager jumped to the sample after a long gap");

    static_assert([]{
        Averager<float> averager;
        averager.Update(1e10f, TimeSpan::Zero());
        averager.Reset();
        return averager.Update(1, TimeSpan::FromSeconds(1)) == 1;
    }(), "Averager kept something past Reset");

    static_assert([]{
        Averager<Vector3<Temperature>> averager;
        Vector3 room(Temperature::FromKelvin(300), Temperature::FromKelvin(300), Temperature::FromKelvin(300));
        averager.Update(room, TimeSpan::Zero());
        return averager.Update(room, TimeSpan::FromSeconds(1)) == room;
    }(), "Averager failed for temperatures");

    template<typename T>
    concept CanAverage = requires { typename Averager<T>; };

    static_assert(CanAverage<float> && CanAverage<TimeSpan> && CanAverage<Vector3<float>> && !CanAverage<int>,
        "Averager took integers");
}

}
