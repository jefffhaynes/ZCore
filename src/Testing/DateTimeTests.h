#pragma once

#include <type_traits>
#include "Array.h"
#include "DateTime.h"

namespace ZCore
{

namespace DateTimeTests
{
    constexpr DateTime Christmas(2026, 12, 25, 20, 48, 45);
    constexpr int64_t ChristmasSeconds = 1798231725;

    static_assert(DateTime() == DateTime::MinValue() && DateTime::MinValue() == DateTime(1, 1, 1), "MinValue failed");
    static_assert(DateTime::MaxValue().GetTicks() == DateTime(9999, 12, 31, 23, 59, 59).GetTicks() + DateTime::TicksPerSecond - 1,
        "MaxValue failed");
    static_assert(DateTime::UnixEpoch() == DateTime(1970, 1, 1), "UnixEpoch failed");

    // As .NET has it.
    static_assert(DateTime(2000, 1, 1).GetTicks() == 630822816000000000, "GetTicks failed");

    static_assert(Christmas.GetYear() == 2026 && Christmas.GetMonth() == 12 && Christmas.GetDay() == 25
        && Christmas.GetHour() == 20 && Christmas.GetMinute() == 48 && Christmas.GetSecond() == 45, "A date didn't come apart");
    static_assert((Christmas + TimeSpan::FromMilliseconds(123)).GetMillisecond() == 123, "GetMillisecond failed");

    constexpr bool IsDate(DateTime time, uint32_t year, uint32_t month, uint32_t day)
    {
        return time.GetYear() == year && time.GetMonth() == month && time.GetDay() == day;
    }

    // The days each side of where a year, a leap day and a century turn.
    static_assert([]{
        constexpr auto day = TimeSpan::FromDays(1);

        return IsDate(DateTime(2027, 1, 1) - day, 2026, 12, 31) && IsDate(DateTime(2026, 12, 31) + day, 2027, 1, 1)
            && IsDate(DateTime(2028, 2, 28) + day, 2028, 2, 29) && IsDate(DateTime(2028, 2, 29) + day, 2028, 3, 1)
            && IsDate(DateTime(2027, 2, 28) + day, 2027, 3, 1) && IsDate(DateTime(2100, 2, 28) + day, 2100, 3, 1)
            && IsDate(DateTime(2000, 2, 28) + day, 2000, 2, 29) && IsDate(DateTime(2000, 3, 1) - day, 2000, 2, 29)
            && IsDate(DateTime::MinValue(), 1, 1, 1) && IsDate(DateTime::MaxValue(), 9999, 12, 31);
    }(), "A day didn't lead to the next");

    static_assert(DateTime::IsLeapYear(2028) && DateTime::IsLeapYear(2000) && !DateTime::IsLeapYear(2026) && !DateTime::IsLeapYear(2100),
        "IsLeapYear failed");
    static_assert(DateTime::GetDaysInMonth(2026, 1) == 31 && DateTime::GetDaysInMonth(2026, 2) == 28
        && DateTime::GetDaysInMonth(2028, 2) == 29 && DateTime::GetDaysInMonth(2026, 4) == 30
        && DateTime::GetDaysInMonth(2026, 0) == 0 && DateTime::GetDaysInMonth(2026, 13) == 0, "GetDaysInMonth failed");

    static_assert(Christmas.GetDayOfWeek() == DayOfWeek::Friday && DateTime(2026, 12, 27).GetDayOfWeek() == DayOfWeek::Sunday
        && DateTime::UnixEpoch().GetDayOfWeek() == DayOfWeek::Thursday, "GetDayOfWeek failed");
    static_assert(DateTime(2026, 1, 1).GetDayOfYear() == 1 && DateTime(2026, 12, 31).GetDayOfYear() == 365
        && DateTime(2028, 12, 31).GetDayOfYear() == 366, "GetDayOfYear failed");

    static_assert(Christmas.GetDate() == DateTime(2026, 12, 25), "GetDate failed");
    static_assert(Christmas.GetTimeOfDay() == TimeSpan::FromSeconds(20 * 3600 + 48 * 60 + 45), "GetTimeOfDay failed");

    constexpr bool IsRejected(uint32_t year, uint32_t month, uint32_t day, uint32_t hour = 0, uint32_t minute = 0, uint32_t second = 0)
    {
        auto time = Christmas;

        return DateTime::Create(year, month, day, hour, minute, second, time) == ReturnCode::OutOfRange && time == Christmas;
    }

    static_assert([]{
        DateTime time;
        return DateTime::Create(2026, 12, 25, 20, 48, 45, time) == ReturnCode::Success && time == Christmas;
    }(), "Create failed");

    static_assert(IsRejected(0, 1, 1) && IsRejected(10000, 1, 1) && IsRejected(2026, 0, 1) && IsRejected(2026, 13, 1)
        && IsRejected(2026, 1, 0) && IsRejected(2026, 1, 32) && IsRejected(2026, 2, 29) && IsRejected(2100, 2, 29)
        && IsRejected(2026, 1, 1, 24) && IsRejected(2026, 1, 1, 0, 60) && IsRejected(2026, 1, 1, 0, 0, 60),
        "A date that doesn't exist was taken");

    static_assert(Christmas.ToUnixTimeSeconds() == ChristmasSeconds && DateTime::FromUnixTimeSeconds(ChristmasSeconds) == Christmas,
        "Unix seconds failed");
    static_assert(Christmas.ToUnixTimeMilliseconds() == ChristmasSeconds * 1000
        && DateTime::FromUnixTimeMilliseconds(ChristmasSeconds * 1000) == Christmas, "Unix milliseconds failed");
    static_assert(Christmas.ToUnixTimeMicroseconds() == ChristmasSeconds * 1000000
        && DateTime::FromUnixTimeMicroseconds(ChristmasSeconds * 1000000) == Christmas, "Unix microseconds failed");
    static_assert(DateTime::FromUnixTimeSeconds(-1) == DateTime(1969, 12, 31, 23, 59, 59)
        && DateTime::FromUnixTimeMilliseconds(-1).ToUnixTimeSeconds() == -1, "A time before 1970 failed");
    static_assert(DateTime::FromUnixTimeSeconds(INT64_MAX) == DateTime::MaxValue()
        && DateTime::FromUnixTimeSeconds(INT64_MIN) == DateTime::MinValue(), "A Unix time out of range didn't stop at the end");

    static_assert(DateTime::FromTicks(Christmas.GetTicks()) == Christmas && DateTime::FromTicks(-1) == DateTime::MinValue()
        && DateTime::FromTicks(INT64_MAX) == DateTime::MaxValue(), "FromTicks failed");

    static_assert(Christmas + TimeSpan::FromDays(7) == DateTime(2027, 1, 1, 20, 48, 45), "Addition operator failed");
    static_assert(Christmas - TimeSpan::FromHours(21) == DateTime(2026, 12, 24, 23, 48, 45), "Subtraction operator failed");
    static_assert(Christmas - DateTime(2026, 12, 24, 20, 48, 44) == TimeSpan::FromSeconds(86401), "Difference failed");
    static_assert(DateTime(2026, 12, 24) - DateTime(2026, 12, 25) == TimeSpan::FromDays(-1), "Negative difference failed");

    static_assert([]{
        auto time = Christmas;
        time += TimeSpan::FromMinutes(1);
        time -= TimeSpan::FromSeconds(30);
        return time == DateTime(2026, 12, 25, 20, 49, 15);
    }(), "Compound assignment failed");

    // To the nearest tick, which a millisecond in binary is only close to.
    static_assert((Christmas + TimeSpan::FromMilliseconds(1)).GetTicks() == Christmas.GetTicks() + 10000
        && (Christmas - TimeSpan::FromMilliseconds(1)).GetTicks() == Christmas.GetTicks() - 10000, "A fraction of a second failed");

    static_assert(DateTime::MinValue() + (DateTime(9999, 12, 31) - DateTime::MinValue()) == DateTime(9999, 12, 31),
        "A span of the whole calendar failed");
    static_assert(Christmas + TimeSpan::PositiveInfinity() == DateTime::MaxValue()
        && Christmas - TimeSpan::PositiveInfinity() == DateTime::MinValue()
        && DateTime::MaxValue() + TimeSpan::FromSeconds(1) == DateTime::MaxValue()
        && DateTime::MinValue() - TimeSpan::FromSeconds(1) == DateTime::MinValue(), "Arithmetic didn't stop at the ends");

    static_assert(Christmas > DateTime(2026, 12, 25) && Christmas < DateTime(2026, 12, 26) && Christmas != DateTime(2026, 12, 25),
        "Comparison failed");

    static_assert([]{
        Array<char, DateTime::MaxStringLength> buffer;
        return (Christmas + TimeSpan::FromMicroseconds(1234)).ToString(buffer) == "2026-12-25T20:48:45.0012340Z"
            && DateTime::MinValue().ToString(buffer) == "0001-01-01T00:00:00.0000000Z";
    }(), "ToString failed");

    static_assert([]{
        Array<char, DateTime::MaxStringLength - 1> buffer;
        return Christmas.ToString(buffer).IsEmpty();
    }(), "ToString in a short buffer isn't empty");

    static_assert(std::is_trivially_copyable_v<DateTime> && sizeof(DateTime) == sizeof(int64_t), "DateTime isn't just its ticks");
}

}
