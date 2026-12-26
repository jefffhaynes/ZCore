#pragma once

#include "CoreMath.h"
#include "Testing/TestSupport.h"
#include "Units/Angle.h"
#include "Vector3.h"

#include <limits>
#include <numbers>

namespace ZCore
{

static_assert(CoreMath::Abs(-5) == 5, "CoreMath::Abs failed for negative integer");
static_assert(CoreMath::Abs(5) == 5, "CoreMath::Abs failed for positive integer");
static_assert(CoreMath::Abs(0) == 0, "CoreMath::Abs failed for zero");
static_assert(AreAlmostEqual(CoreMath::Abs(-1.25f), 1.25f), "CoreMath::Abs failed for float");

static_assert(CoreMath::Clamp(-1, 0, 10) == 0, "CoreMath::Clamp failed for lower bound");
static_assert(CoreMath::Clamp(5, 0, 10) == 5, "CoreMath::Clamp failed for in-range value");
static_assert(CoreMath::Clamp(11, 0, 10) == 10, "CoreMath::Clamp failed for upper bound");

static_assert(!CoreMath::IsPowerOfTwo(0), "CoreMath::IsPowerOfTwo failed for zero");
static_assert(CoreMath::IsPowerOfTwo(1), "CoreMath::IsPowerOfTwo failed for one");
static_assert(CoreMath::IsPowerOfTwo(2), "CoreMath::IsPowerOfTwo failed for two");
static_assert(!CoreMath::IsPowerOfTwo(3), "CoreMath::IsPowerOfTwo failed for three");
static_assert(CoreMath::IsPowerOfTwo(1024), "CoreMath::IsPowerOfTwo failed for large power of two");

constexpr auto cm_delta = []{
    auto value = CoreMath::Exp(1.0f);
    return CoreMath::Abs(value - std::numbers::e_v<float>);
}();

static_assert(cm_delta < 0.00001f, "CoreMath failed");


constexpr auto cm_delta2 = []{
    auto value = CoreMath::Exp(0.0f);
    return CoreMath::Abs(value - 1.0f);
}();

static_assert(cm_delta2 < 0.00001f, "CoreMath failed");


constexpr auto cm_delta3 = []{
    auto value = CoreMath::Exp(2.0f);
    return CoreMath::Abs(value - std::numbers::e_v<float> * std::numbers::e_v<float>);
}();

static_assert(cm_delta3 < 0.00001f, "CoreMath failed");


// e^-5
constexpr auto cm_delta4 = []{
    auto value = CoreMath::Exp(-5.0f);
    return CoreMath::Abs(value - 0.006737947f);
}();

static_assert(cm_delta4 < 0.00001f, "CoreMath failed");


constexpr auto cm_delta5 = []{
    auto value = CoreMath::Exp(-1.0f);
    return CoreMath::Abs(value - 0.36787944117f);
}();

static_assert(cm_delta5 < 0.00001f, "CoreMath failed");

static_assert([]{
    constexpr auto expNeg2 = CoreMath::Exp(-2.0f);
    constexpr auto expNeg1 = CoreMath::Exp(-1.0f);
    constexpr auto exp0 = CoreMath::Exp(0.0f);
    constexpr auto exp1 = CoreMath::Exp(1.0f);
    return expNeg2 < expNeg1 && expNeg1 < exp0 && exp0 < exp1;
}(), "CoreMath::Exp monotonicity failed");

namespace CoreMathTests
{
    constexpr auto Infinity = std::numeric_limits<float>::infinity();
    constexpr auto NotANumber = std::numeric_limits<float>::quiet_NaN();

    constexpr bool IsWithin(float value, double expected, double relative)
    {
        auto error = static_cast<double>(value) - expected;
        return CoreMath::Abs(error) <= CoreMath::Abs(expected) * relative;
    }

    static_assert(IsWithin(CoreMath::Exp(-3.1f), 0.04504920456, 3e-7), "Exp failed below -3");
    static_assert(IsWithin(CoreMath::Exp(10), 22026.465794806718, 3e-7), "Exp failed above 3");
    static_assert(IsWithin(CoreMath::Exp(-80), 1.8048513878e-35, 3e-7), "Exp failed for a tiny result");
    static_assert(IsWithin(CoreMath::Exp(88), 1.6516362549e38, 3e-7), "Exp failed for a huge result");
    static_assert(CoreMath::Exp(89) == Infinity && CoreMath::Exp(Infinity) == Infinity, "Exp didn't overflow");
    static_assert(CoreMath::Exp(-104) == 0 && CoreMath::Exp(-Infinity) == 0, "Exp didn't underflow");
    static_assert(CoreMath::Exp(NotANumber) != CoreMath::Exp(NotANumber), "Exp lost NaN");

    static_assert(IsWithin(CoreMath::ExpM1(-1e-8f), -9.99999995e-9, 3e-7), "ExpM1 lost the digits of a small result");
    static_assert(IsWithin(CoreMath::ExpM1(1), 1.718281828459045, 3e-7), "ExpM1 failed");
    static_assert(CoreMath::ExpM1(-Infinity) == -1 && CoreMath::ExpM1(0) == 0, "ExpM1 failed at its ends");

    static_assert(CoreMath::Abs(-Infinity) == Infinity, "CoreMath::Abs failed for infinity");

    static_assert(CoreMath::IsFinite(0.0f) && CoreMath::IsFinite(std::numeric_limits<float>::max()) && CoreMath::IsFinite(5),
        "CoreMath::IsFinite failed for a finite value");
    static_assert(!CoreMath::IsFinite(NotANumber), "CoreMath::IsFinite failed for NaN");
    static_assert(CoreMath::IsFinite(Angle::FromDegrees(5)) && !CoreMath::IsFinite(Angle::FromDegrees(NotANumber)),
        "CoreMath::IsFinite failed for a unit");
    static_assert(CoreMath::IsFinite(Vector3<float>(1, 2, 3)) && !CoreMath::IsFinite(Vector3<float>(1, 2, NotANumber)),
        "CoreMath::IsFinite failed for a vector");
}

}
