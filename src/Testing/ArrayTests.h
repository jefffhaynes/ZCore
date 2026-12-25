#pragma once

#include "Array.h"

namespace ArrayTests
{
    constexpr Array<const int, 5> testArray = {1, 2, 3, 4, 5};

    static_assert(testArray.GetLength() == 5, "GetLength method failed");
    static_assert(testArray.TryCompare(0, 1), "TryCompare failed");

    static_assert([]{
        Array<int, 5> mutableArray = {1, 2, 3, 4, 5};
        if(mutableArray.Set(0, 2) != ReturnCode::Success)
        {
            return false;
        }

        return mutableArray.TryCompare(0, 2);
    }(), "Set method failed");

    static_assert([]{
        int value = 0;
        if(testArray.Get(0, value) != ReturnCode::Success)
        {
            return false;
        }

        return value == 1;
    }(), "Get method failed");

    static_assert([]{
        int value = 0;
        return testArray.Get(5, value) == ReturnCode::OutOfRange;
    }(), "Get method failed");

    static_assert([]{
        int value = 0;
        if(!testArray.TryGet(0, value))
        {
            return false;
        }

        return value == 1;
    }(), "TryGet method failed");

    static_assert([]{
        int value = 0;
        return testArray.TryGet(5, value) == false;
    }(), "TryGet method failed");

    static_assert([]{
        auto slice = testArray.Take(3);
        if(slice.GetLength() != 3)
        {
            return false;
        }

        return slice.TryCompare(0, 1);
    }(), "Take method failed");

    static_assert([]{
        auto slice = testArray.Skip(3);
        if(slice.GetLength() != 2)
        {
            return false;
        }

        return slice.TryCompare(0, 4);
    }(), "Skip method failed");

    static_assert([]{
        auto* hello = "Hello";
        auto* world = "World";
        Array<const char*, 2> mutableArray = {hello};

        if(mutableArray.Contains(world))
        {
            return false;
        }
        
        if(mutableArray.GetCount() != 1)
        {
            return false;
        }

        if(mutableArray.Add(world) != ReturnCode::Success)
        {
            return false;
        }

        if(!mutableArray.Contains(world))
        {
            return false;
        }

        if(mutableArray.Add(world) != ReturnCode::OutOfMemory)
        {
            return false;
        }

        if(mutableArray.GetCount() != 2)
        {
            return false;
        }

        mutableArray.Remove(hello);

        if(mutableArray.GetCount() != 1)
        {
            return false;
        }

        return true;
    }(), "Add/Remove/GetCount/Contains method failed");

    // initialization tests
    static_assert([]{
        Array<uint8_t, 3> full = {1, 2, 255};
        Array<uint8_t, 3> partial = {1};
        Array<uint8_t, 3> empty;

        return full.TryCompare(0, 1) && full.TryCompare(1, 2) && full.TryCompare(2, 255)
            && partial.TryCompare(0, 1) && partial.TryCompare(1, 0) && partial.TryCompare(2, 0)
            && empty.TryCompare(0, 0) && empty.TryCompare(2, 0);
    }(), "Initializing from a list failed");

    template<typename T, auto... Values>
    concept Holds = requires { T{Values...}; };

    static_assert(Holds<Array<uint8_t, 2>, 0, 255> && Holds<Array<float, 1>, 1>, "Array refused values that fit");
    static_assert(!Holds<Array<uint8_t, 2>, 0, 256> && !Holds<Array<uint8_t, 1>, -1>, "Array accepted a value that doesn't fit");
    static_assert(!Holds<Array<int, 2>, 1, 2, 3>, "Array accepted too many values");

    struct Point
    {
        int X = 0;
        float Y = 2;
    };

    constexpr uint32_t CountPoints(const Array<Point, 3>& points = {})
    {
        return points.GetLength();
    }

    constexpr Array<Point, 3> MakePoints()
    {
        return {};
    }

    static_assert([]{
        Array<Point, 3> points = {Point{1, 1}};
        auto first = points.Get<0>().X == 1 && points.Get<0>().Y == 1 && points.Get<2>().Y == 2;
        points = {};

        return first && points.Get<0>().X == 0 && points.Get<0>().Y == 2 && MakePoints().Get<2>().Y == 2
            && CountPoints() == 3 && CountPoints({}) == 3;
    }(), "Empty braces failed for elements with values of their own");

    static_assert([]{
        Array<int, 2> original = {1, 2};
        Array<int, 2> copy = original;
        Array<int, 2> braced{original};
        original.Fill(0);

        return copy.TryCompare(1, 2) && braced.TryCompare(1, 2);
    }(), "Copying failed");
}
