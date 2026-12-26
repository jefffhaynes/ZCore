#pragma once

#include <zephyr/drivers/rtc.h>

#include "DateTime.h"
#include "Device.h"
#include "ErrorConverter.h"

namespace ZCore
{

// A clock that keeps the date, on a chip of its own or in the SoC, through Zephyr's RTC API. It's kept in UTC.
class RealTimeClock : public Device
{
public:
    constexpr explicit RealTimeClock(const struct device* device) : Device(device)
    {
    }

    // InvalidData if the clock has never been set, or has lost its power since.
    ReturnCode GetTime(DateTime& time) const
    {
        auto rc = FailIfNotReady();
        CHECK_RETURN_CODE(rc);

        rtc_time value = {};
        auto err = rtc_get_time(GetDevice(), &value);

        if(err == -ENODATA)
        {
            return ReturnCode::InvalidData;
        }

        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        DateTime wholeSeconds;

        // A field below its range wraps to far above it.
        rc = DateTime::Create(
            static_cast<uint32_t>(value.tm_year + FirstYear),
            static_cast<uint32_t>(value.tm_mon + 1),
            static_cast<uint32_t>(value.tm_mday),
            static_cast<uint32_t>(value.tm_hour),
            static_cast<uint32_t>(value.tm_min),
            static_cast<uint32_t>(value.tm_sec),
            wholeSeconds);

        if(rc != ReturnCode::Success)
        {
            return ReturnCode::InvalidData;
        }

        time = DateTime::FromTicks(wholeSeconds.GetTicks() + value.tm_nsec / DateTime::NanosecondsPerTick);

        return ReturnCode::Success;
    }

    // Most clocks count whole seconds and drop the rest, and many only hold the years 2000 to 2099.
    ReturnCode SetTime(DateTime time) const
    {
        auto rc = FailIfNotReady();
        CHECK_RETURN_CODE(rc);

        rtc_time value = {};
        value.tm_year = static_cast<int>(time.GetYear()) - FirstYear;
        value.tm_mon = static_cast<int>(time.GetMonth()) - 1;
        value.tm_mday = static_cast<int>(time.GetDay());
        value.tm_hour = static_cast<int>(time.GetHour());
        value.tm_min = static_cast<int>(time.GetMinute());
        value.tm_sec = static_cast<int>(time.GetSecond());
        value.tm_nsec = static_cast<int>(time.GetTicks() % DateTime::TicksPerSecond * DateTime::NanosecondsPerTick);
        value.tm_wday = static_cast<int>(time.GetDayOfWeek());
        value.tm_yday = Unknown;
        value.tm_isdst = Unknown;

        auto err = rtc_set_time(GetDevice(), &value);
        return ErrorConverter::Convert(err);
    }

private:
    static constexpr int FirstYear = 1900;
    static constexpr int Unknown = -1;
};

}
