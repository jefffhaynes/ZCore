#pragma once

#include <type_traits>
#include <utility>
#include "Span.h"

namespace ZCore
{

namespace SpanTests
{
    constexpr int testArray[5] = {1, 2, 3, 4, 5};
    constexpr Span<const int> testSpan(testArray);

    static_assert(testSpan.GetData() == testArray, "GetData method failed");
    static_assert(testSpan.GetLength() == 5, "GetLength method failed");
    static_assert(!testSpan.IsEmpty(), "IsEmpty method failed");

    constexpr Span<const int> emptySpan;
    static_assert(emptySpan.IsEmpty(), "IsEmpty method failed for empty span");

    constexpr Span<const int> takenSpan = testSpan.Take(3);
    static_assert(takenSpan.GetLength() == 3, "Take method failed");
    static_assert(takenSpan.TryCompare(0, 1), "Take method failed");

    constexpr Span<const int> skippedSpan = testSpan.Skip(3);
    static_assert(skippedSpan.GetLength() == 2, "Skip method failed");
    static_assert(skippedSpan.TryCompare(0, 4), "Skip method failed");

    static_assert([]{
        int mutableArray[5] = {1, 2, 3, 4, 5};
        Span<int> mutableSpan(mutableArray);
        if(mutableSpan.Set(0, 2) != ReturnCode::Success)
        {
            return false;
        }

        return mutableSpan.TryCompare(0, 2);
    }(), "Set method failed");

    static_assert(testSpan.Take(3).Overlaps(testSpan.Skip(2)), "Overlaps method failed");
    static_assert(!testSpan.Take(2).Overlaps(testSpan.Skip(3)), "Overlaps method failed");
    static_assert(!testSpan.Take(0).Overlaps(testSpan), "Overlaps method failed for empty span");
    static_assert(!testSpan.Skip(2).Take(0).Overlaps(testSpan), "Overlaps method failed for an empty span inside");
    static_assert(!testSpan.Overlaps(testSpan.Skip(2).Take(0)), "Overlaps method failed for an empty span inside");
    static_assert(!testSpan.Skip(testSpan.GetLength()).Overlaps(testSpan), "Overlaps method failed for an empty span at the end");

    static_assert([]{
        int values[5] = {1, 2, 3, 4, 5};
        Span<int> span(values);
        span.ShiftLeft(2);
        return span.TryCompare(0, 3) && span.TryCompare(1, 4) && span.TryCompare(2, 5)
            && span.TryCompare(3, 4) && span.TryCompare(4, 5);
    }(), "ShiftLeft method failed");

    static_assert([]{
        int values[3] = {1, 2, 3};
        Span<int> span(values);
        span.ShiftLeft(0);
        span.ShiftLeft(3);  // whole span discarded - storage untouched
        span.ShiftLeft(7);  // beyond length - no-op
        return span.TryCompare(0, 1) && span.TryCompare(1, 2) && span.TryCompare(2, 3);
    }(), "ShiftLeft boundary handling failed");

    static_assert([]{
        int value = 0;
        if(testSpan.Get(0, value) != ReturnCode::Success)
        {
            return false;
        }

        return value == 1;
    }(), "Get method failed");

    static_assert([]{
        int value = 0;
        return testSpan.Get(5, value) == ReturnCode::OutOfRange;
    }(), "Get method failed");

    static_assert([]{
        int value = 0;
        if(!testSpan.TryGet(0, value))
        {
            return false;
        }

        return value == 1;
    }(), "TryGet method failed");

    static_assert([]{
        int value = 0;
        return !testSpan.TryGet(5, value);
    }(), "TryGet method failed");

    static_assert([]{
        int dest[5] = {0};
        Span<int> destSpan(dest);
        if(testSpan.CopyTo(destSpan) != ReturnCode::Success)
        {
            return false;
        }

        return destSpan.TryCompare(0, 1);
    }(), "CopyTo method failed");

    static_assert([]{
        int dest[4] = {0};
        Span<int> destSpan(dest);
        return testSpan.CopyTo(destSpan) == ReturnCode::InvalidLength;
    }(), "CopyTo method failed");

    static_assert([]{
        int dest[6] = {0};
        Span<int> destSpan(dest);
        if(testSpan.CopyTo(destSpan, 1) != ReturnCode::Success)
        {
            return false;
        }

        return destSpan.TryCompare(1, 1);
    }(), "CopyTo method failed");

    static_assert([]{
        int dest[5] = {1, 2, 3, 4, 5};
        Span<int> destSpan(dest);
        return testSpan.SequenceEquals(destSpan);
    }(), "SequenceEquals method failed");

    static_assert([]{
        int values[5] = {1, 2, 3, 4, 5};
        const Span<int> span(values);

        return span.SequenceEquals(testSpan) && span.SequenceEquals(span) && span.SequenceEquals(testArray);
    }(), "SequenceEquals failed between mutable and const spans");

    static_assert([]{
        int values[5] = {1, 2, 3, 4, 6};
        Span<int> span(values);

        return !span.SequenceEquals(testSpan) && !span.Take(4).SequenceEquals(testSpan)
            && !span.SequenceEquals(testSpan.Take(4)) && !span.SequenceEquals(Span<const int>())
            && span.Take(0).SequenceEquals(Span<const int>());
    }(), "SequenceEquals matched a different span");

    constexpr int TimesTwo(int value)
    {
        return value * 2;
    }

    static_assert([]{
        int dest[5] = {0};
        Span<int> destSpan(dest);
        if(testSpan.CopyTo(destSpan, TimesTwo) != ReturnCode::Success)
        {
            return false;
        }

        return destSpan.TryCompare(0, 2);
    }(), "CopyTo method failed");
    
    static_assert([]{
        int dest[4] = {0};
        Span<int> destSpan(dest);
        return testSpan.CopyTo(destSpan, TimesTwo) == ReturnCode::InvalidLength;
    }(), "CopyTo method failed");

    // skip test
    static_assert([]{
        int dest[5] = {0};
        Span<int> destSpan(dest);
        if(testSpan.Skip(2).CopyTo(destSpan) != ReturnCode::Success)
        {
            return false;
        }

        return destSpan.TryCompare(0, 3);
    }(), "Skip method failed");

    // take test
    static_assert([]{
        int dest[5] = {0};
        Span<int> destSpan(dest);
        if(testSpan.Take(2).CopyTo(destSpan) != ReturnCode::Success)
        {
            return false;
        }

        return destSpan.TryCompare(0, 1);
    }(), "Take method failed");

    // iterator tests
    static_assert([]{
        int sum = 0;
        for(auto& value : testSpan)
        {
            sum += value;
        }

        return sum == 15;
    }(), "Iterator failed");

    // element reference tests
    struct Point
    {
        int X;
        int Y;
    };

    static_assert([]{
        Point points[] = {{1, 2}, {3, 4}};
        Span<Point> span(points);
        auto& last = span[1];
        last.X = 5;
        span[0].Y = 6;

        return points[1].X == 5 && points[0].Y == 6 && &last == &points[1];
    }(), "Indexing didn't reach the element itself");

    static_assert(&testSpan[4] == &testArray[4], "Indexing a const span failed");
    static_assert(std::is_same_v<decltype(std::declval<Span<int>&>()[0]), int&>
        && std::is_same_v<decltype(std::declval<const Span<int>&>()[0]), const int&>
        && std::is_same_v<decltype(std::declval<Span<const int>&>()[0]), const int&>,
        "Indexing gave the wrong kind of reference");

    static_assert([]{
        Point points[] = {{1, 2}, {3, 4}};
        Span<Point> span(points);
        const Span<Point> readOnly(points);

        auto item = span.begin();
        item->X = 7;
        ++item;
        item->Y = 8;

        auto readOnlyItem = readOnly.begin();
        return points[0].X == 7 && points[1].Y == 8 && readOnlyItem->X == 7
            && std::is_same_v<decltype(readOnlyItem.operator->()), const Point*>;
    }(), "Reaching a member through an iterator failed");

    // iterator overrun test
    static_assert([]{
        auto it = testSpan.begin();
        while(it != testSpan.end())
        { 
            ++it;
        }

        ++it;
        
        return it == testSpan.end();
    }(), "Iterator overrun failed");

    // conversion tests
    struct Base
    {
        int First;
    };

    struct Derived : Base
    {
        int Second;
    };

    static_assert(std::is_convertible_v<Span<int>, Span<const int>>, "Span didn't convert to a const one");
    static_assert(!std::is_convertible_v<Span<const int>, Span<int>>, "Span converted from a const one");
    static_assert(!std::is_convertible_v<Span<Derived>, Span<Base>>, "Span converted to a base class's");
    static_assert(!std::is_convertible_v<Span<Derived>, Span<const Base>>, "Span converted to a base class's");
    static_assert(!std::is_constructible_v<Span<const Derived>, Span<Base>>, "Span converted to a derived class's");
    static_assert(std::is_same_v<decltype(std::declval<const Span<int>&>().Take(1)), Span<const int>>
        && std::is_same_v<decltype(std::declval<const Span<int>&>().Skip(1)), Span<const int>>,
        "Part of a const Span could be written to");
    static_assert(std::is_same_v<decltype(std::declval<Span<int>&>().Take(1)), Span<int>>
        && std::is_same_v<decltype(std::declval<Span<int>&>().Skip(1)), Span<int>>,
        "Part of a Span couldn't be written to");
    static_assert(std::is_convertible_v<int(&)[2], Span<const int>>, "Span didn't view an array");
    static_assert(!std::is_convertible_v<const int(&)[2], Span<int>>, "Span viewed a const array as one that isn't");
    static_assert(!std::is_convertible_v<Derived(&)[2], Span<const Base>>, "Span viewed an array as a base class's");

    static_assert(testSpan.Aggregate<int>([](int sum, int value) constexpr { return sum + value; }, 100) == 115
        && Span<const int>().Aggregate<int>([](int sum, int value) constexpr { return sum + value; }, 100) == 100,
        "Aggregate didn't start from its seed");
    static_assert(Span<const int>().Aggregate<int>([](int sum, int value, uint32_t) constexpr { return sum + value; }, 100) == 100,
        "Aggregate dropped the seed of an empty span");
    static_assert(testSpan.Aggregate([](int a, int b) constexpr { return a * b; }) == 120,
        "Aggregate failed for a span of const");
}

}
