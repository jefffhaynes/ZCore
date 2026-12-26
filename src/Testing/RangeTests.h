#pragma once

#include <cmath>
#include <limits>

#include "Range.h"
#include "Units/Voltage.h"

namespace ZCore
{

constexpr Range<float> TestRange{0.0f, 10.0f};

// Test cases for Min and Max methods
static_assert(TestRange.Min() == 0, "Min method failed");
static_assert(TestRange.Max() == 10, "Max method failed");

// Test case for Size method
static_assert(TestRange.Size() == 10, "Size method failed");

// Test case for Reverse method
static_assert(TestRange.Reverse().Min() == 10, "Reverse method failed on min");
static_assert(TestRange.Reverse().Max() == 0, "Reverse method failed on max");

// Test cases for Clamp method
static_assert(TestRange.Clamp(-5) == 0, "Clamp method failed for lower bound");
static_assert(TestRange.Clamp(15) == 10, "Clamp method failed for upper bound");
static_assert(TestRange.Clamp(5) == 5, "Clamp method failed for within range");

// Test cases for Contains method
static_assert(TestRange.Contains(-5) == false, "Contains method failed for lower bound");
static_assert(TestRange.Contains(15) == false, "Contains method failed for upper bound");
static_assert(TestRange.Contains(0) == true, "Contains method failed for within range");
static_assert(TestRange.Contains(5) == true, "Contains method failed for within range");
static_assert(TestRange.Contains(10) == true, "Contains method failed for within range");

constexpr Range<float> TestScaledToRange{0.0f, 1.0f};

// Test cases for ScaleTo method
static_assert(TestRange.ScaleTo(TestScaledToRange, 5) == 0.5f, "ScaleTo method failed");
static_assert(TestRange.ScaleTo(TestRange, 5) == 5.0f, "ScaleTo method failed");

// Test cases for ScaleToFloor method
static_assert(TestRange.ScaleToFloor(TestScaledToRange, 5) == 0.0f, "ScaleToFloor method failed");

// Test cases for ScaleToCeiling method
static_assert(TestRange.ScaleToCeiling(TestScaledToRange, 5) == 1.0f, "ScaleToCeiling method failed");

namespace RangeTests
{
    constexpr auto NotANumber = std::numeric_limits<float>::quiet_NaN();

    static_assert(TestRange.Clamp(NotANumber) == 0 && !TestRange.Contains(NotANumber), "NaN counted as in range");

    static_assert(TestRange.Reverse().Contains(5) && !TestRange.Reverse().Contains(11) && !TestRange.Reverse().Contains(-1),
        "Contains method failed for a reversed range");
    static_assert(TestRange.Reverse().Clamp(5) == 5 && TestRange.Reverse().Clamp(11) == 10 && TestRange.Reverse().Clamp(-1) == 0,
        "Clamp method failed for a reversed range");

    static_assert(TestRange.ScaleTo(TestScaledToRange.Reverse(), 1) == 0.9f, "ScaleTo method failed for a reversed range");

    constexpr Range<int> Percent{0, 100};
    constexpr Range<int> Steps{0, 7};

    static_assert(Percent.ScaleToFloor(Steps, 50) == 3 && Percent.ScaleToCeiling(Steps, 50) == 4,
        "Scaling integers to a step truncated twice");
    static_assert(Percent.ScaleToFloor(Steps, 100) == 7 && Percent.ScaleToCeiling(Steps, 100) == 7
        && Percent.ScaleToFloor(Steps, 0) == 0 && Percent.ScaleToCeiling(Steps, 0) == 0,
        "Scaling integers moved one that was on a step");
    static_assert(Percent.ScaleToFloor(Range<int>(-7, 0), 50) == -4 && Percent.ScaleToCeiling(Range<int>(-7, 0), 50) == -3,
        "Scaling integers rounded towards zero");
    static_assert(Range<int>(0, 2000000000).ScaleToFloor(Range<int>(0, 1000), 1000000000) == 500,
        "Scaling integers overflowed");

    // Each step, scaled out and back, is still itself.
    template<typename T>
    constexpr bool KeepsSteps(Range<T> range, int count)
    {
        auto steps = Range<float>(0, count);

        for(int i = 0; i <= count; i++)
        {
            auto value = steps.ScaleTo(range, i);

            if(range.ScaleToFloor(steps, value) != i || range.ScaleToCeiling(steps, value) != i)
            {
                return false;
            }
        }

        return true;
    }

    static_assert(KeepsSteps(Range<float>(0, 1), 4), "A step from 0 to 1 moved");
    static_assert(KeepsSteps(Range<float>(0, 1000), 13), "A step in the hundreds moved");
    static_assert(KeepsSteps(Range<float>(-90, 90), 11), "A step below zero moved");
    static_assert(KeepsSteps(Range<float>(1000, 0), 3), "A step of a reversed range moved");
    static_assert(KeepsSteps(Range<Voltage>(Voltage::FromVolts(0), Voltage::FromVolts(48)), 19), "A step of a unit moved");
}

}
