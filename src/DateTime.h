#pragma once

#include <compare>
#include <stdint.h>
#include "CoreString.h"
#include "DayOfWeek.h"
#include "ReturnCode.h"
#include "StringFormatter.h"
#include "TimeSpan.h"

namespace ZCore
{

// A date and time in UTC, as .NET counts them: ticks of 100 ns since the start of year 1, up to the end of year 9999.
// Arithmetic past either end stops there.
struct DateTime
{
public:
    static constexpr int64_t NanosecondsPerTick = 100;
    static constexpr int64_t TicksPerSecond = 10000000;
    static constexpr uint32_t MaxStringLength = 28;

    constexpr DateTime() = default;

    // For a date known at compile time: one that doesn't exist won't build. Create takes any other.
    consteval DateTime(uint32_t year, uint32_t month, uint32_t day, uint32_t hour = 0, uint32_t minute = 0, uint32_t second = 0)
    {
        if(Create(year, month, day, hour, minute, second, *this) != ReturnCode::Success)
        {
            NoSuchDate();
        }
    }

    static constexpr ReturnCode Create(uint32_t year, uint32_t month, uint32_t day, uint32_t hour, uint32_t minute, uint32_t second,
        DateTime& time)
    {
        if(year < 1 || year > MaxYear || day < 1 || day > GetDaysInMonth(year, month)
            || hour >= HoursPerDay || minute >= MinutesPerHour || second >= SecondsPerMinute)
        {
            return ReturnCode::OutOfRange;
        }

        time._ticks = CountDays(year, month, day) * TicksPerDay + hour * TicksPerHour + minute * TicksPerMinute
            + second * TicksPerSecond;

        return ReturnCode::Success;
    }

    static constexpr DateTime MinValue() { return DateTime(); }
    static constexpr DateTime MaxValue() { return FromTicks(MaxTicks); }
    static constexpr DateTime UnixEpoch() { return FromTicks(UnixEpochTicks); }

    static constexpr DateTime FromTicks(int64_t ticks)
    {
        DateTime time;
        time._ticks = ticks < 0 ? 0 : ticks > MaxTicks ? MaxTicks : ticks;

        return time;
    }

    static constexpr DateTime FromUnixTimeSeconds(int64_t seconds) { return FromUnixTime(seconds, TicksPerSecond); }
    static constexpr DateTime FromUnixTimeMilliseconds(int64_t milliseconds) { return FromUnixTime(milliseconds, TicksPerMillisecond); }
    static constexpr DateTime FromUnixTimeMicroseconds(int64_t microseconds) { return FromUnixTime(microseconds, TicksPerMicrosecond); }

    constexpr int64_t GetTicks() const { return _ticks; }

    // Rounded down, before 1970 as well.
    constexpr int64_t ToUnixTimeSeconds() const { return ToUnixTime(TicksPerSecond); }
    constexpr int64_t ToUnixTimeMilliseconds() const { return ToUnixTime(TicksPerMillisecond); }
    constexpr int64_t ToUnixTimeMicroseconds() const { return ToUnixTime(TicksPerMicrosecond); }

    constexpr uint32_t GetYear() const { return GetCalendarDate().Year; }
    constexpr uint32_t GetMonth() const { return GetCalendarDate().Month; }
    constexpr uint32_t GetDay() const { return GetCalendarDate().Day; }
    constexpr uint32_t GetHour() const { return static_cast<uint32_t>(_ticks / TicksPerHour % HoursPerDay); }
    constexpr uint32_t GetMinute() const { return static_cast<uint32_t>(_ticks / TicksPerMinute % MinutesPerHour); }
    constexpr uint32_t GetSecond() const { return static_cast<uint32_t>(_ticks / TicksPerSecond % SecondsPerMinute); }
    constexpr uint32_t GetMillisecond() const { return static_cast<uint32_t>(_ticks / TicksPerMillisecond % MillisecondsPerSecond); }

    // From 1.
    constexpr uint32_t GetDayOfYear() const
    {
        return static_cast<uint32_t>(_ticks / TicksPerDay - CountDays(GetYear(), 1, 1)) + 1;
    }

    // The first day was a Monday.
    constexpr DayOfWeek GetDayOfWeek() const { return static_cast<DayOfWeek>((_ticks / TicksPerDay + 1) % DaysPerWeek); }

    constexpr DateTime GetDate() const { return FromTicks(_ticks - _ticks % TicksPerDay); }
    constexpr TimeSpan GetTimeOfDay() const { return *this - GetDate(); }

    static constexpr bool IsLeapYear(uint32_t year)
    {
        return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    }

    // 0 if there's no such month.
    static constexpr uint32_t GetDaysInMonth(uint32_t year, uint32_t month)
    {
        switch(month)
        {
            case 2: return IsLeapYear(year) ? 29 : 28;
            case 4:
            case 6:
            case 9:
            case 11: return 30;
            default: return month >= 1 && month <= MonthsPerYear ? 31 : 0;
        }
    }

    // ISO 8601, as in 2026-12-25T20:48:45.1234567Z. Empty if the buffer is shorter than MaxStringLength.
    constexpr String ToString(Span<char> buffer) const
    {
        auto date = GetCalendarDate();

        return StringFormatter::Format(buffer, "%04u-%02u-%02uT%02u:%02u:%02u.%07uZ", date.Year, date.Month, date.Day,
            GetHour(), GetMinute(), GetSecond(), static_cast<uint32_t>(_ticks % TicksPerSecond));
    }

    constexpr DateTime operator+(TimeSpan duration) const
    {
        constexpr auto limit = static_cast<TimeSpan::ValueType>(MaxTicks / TicksPerSecond + 1);
        auto seconds = duration.ToSeconds();

        // Infinity and NaN have no ticks to become.
        if(!(seconds < limit))
        {
            return MaxValue();
        }

        if(seconds <= -limit)
        {
            return MinValue();
        }

        // The whole seconds go apart, as a double can't hold the ticks of many years exactly.
        auto whole = static_cast<int64_t>(seconds);
        auto fraction = (seconds - static_cast<TimeSpan::ValueType>(whole)) * TicksPerSecond;
        auto rounding = fraction < 0 ? -0.5 : 0.5;

        return FromTicks(_ticks + whole * TicksPerSecond + static_cast<int64_t>(fraction + rounding));
    }

    constexpr DateTime operator-(TimeSpan duration) const { return *this + -duration; }

    // Over 17 years or more this can be a tick or so off. GetTicks and the Unix times are exact.
    constexpr TimeSpan operator-(const DateTime& other) const
    {
        return TimeSpan::FromSeconds(static_cast<TimeSpan::ValueType>(_ticks - other._ticks) / TicksPerSecond);
    }

    constexpr DateTime& operator+=(TimeSpan duration) { return *this = *this + duration; }
    constexpr DateTime& operator-=(TimeSpan duration) { return *this = *this - duration; }

    constexpr auto operator<=>(const DateTime& other) const = default;

private:
    static constexpr uint32_t MaxYear = 9999;
    static constexpr uint32_t MonthsPerYear = 12;
    static constexpr uint32_t DaysPerWeek = 7;
    static constexpr uint32_t HoursPerDay = 24;
    static constexpr uint32_t MinutesPerHour = 60;
    static constexpr uint32_t SecondsPerMinute = 60;
    static constexpr uint32_t MillisecondsPerSecond = 1000;

    static constexpr int64_t TicksPerMicrosecond = TicksPerSecond / 1000000;
    static constexpr int64_t TicksPerMillisecond = TicksPerSecond / MillisecondsPerSecond;
    static constexpr int64_t TicksPerMinute = TicksPerSecond * SecondsPerMinute;
    static constexpr int64_t TicksPerHour = TicksPerMinute * MinutesPerHour;
    static constexpr int64_t TicksPerDay = TicksPerHour * HoursPerDay;

    static constexpr int64_t MaxTicks = 3155378975999999999;
    static constexpr int64_t UnixEpochTicks = 621355968000000000;

    // The calendar repeats after this many days, which is 400 years.
    static constexpr uint32_t DaysPerEra = 146097;
    static constexpr uint32_t YearsPerEra = 400;

    // From 1 March of year 0 to the first day.
    static constexpr uint32_t DaysBeforeFirst = 306;

    int64_t _ticks = 0;

    struct CalendarDate
    {
        uint32_t Year;
        uint32_t Month;
        uint32_t Day;
    };

    // Not constexpr, so that calling it stops the build.
    static void NoSuchDate();

    static constexpr DateTime FromUnixTime(int64_t count, int64_t ticksPerCount)
    {
        if(count > (MaxTicks - UnixEpochTicks) / ticksPerCount)
        {
            return MaxValue();
        }

        if(count < -UnixEpochTicks / ticksPerCount)
        {
            return MinValue();
        }

        return FromTicks(UnixEpochTicks + count * ticksPerCount);
    }

    constexpr int64_t ToUnixTime(int64_t ticksPerCount) const
    {
        return _ticks / ticksPerCount - UnixEpochTicks / ticksPerCount;
    }

    // Both ways between days and dates take the year to start in March, which puts the leap day last. The months then start
    // (153 * month + 2) / 5 days in. See https://howardhinnant.github.io/date_algorithms.html.
    static constexpr int64_t CountDays(uint32_t year, uint32_t month, uint32_t day)
    {
        auto isBeforeMarch = month < 3;
        auto shiftedYear = isBeforeMarch ? year - 1 : year;
        auto shiftedMonth = isBeforeMarch ? month + 9 : month - 3;
        auto dayOfYear = (153 * shiftedMonth + 2) / 5 + day - 1;

        return static_cast<int64_t>(shiftedYear * 365 + shiftedYear / 4 - shiftedYear / 100 + shiftedYear / 400 + dayOfYear)
            - DaysBeforeFirst;
    }

    constexpr CalendarDate GetCalendarDate() const
    {
        auto days = static_cast<uint32_t>(_ticks / TicksPerDay) + DaysBeforeFirst;
        auto era = days / DaysPerEra;
        auto dayOfEra = days % DaysPerEra;
        auto yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
        auto dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
        auto shiftedMonth = (5 * dayOfYear + 2) / 153;
        auto isBeforeMarch = shiftedMonth >= 10;

        return {
            era * YearsPerEra + yearOfEra + (isBeforeMarch ? 1 : 0),
            isBeforeMarch ? shiftedMonth - 9 : shiftedMonth + 3,
            dayOfYear - (153 * shiftedMonth + 2) / 5 + 1
        };
    }
};

}
