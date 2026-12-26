#include <zephyr/device.h>
#include <zephyr/drivers/rtc.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "RealTimeClock.h"

using namespace ZCore;

namespace
{
    constexpr DateTime Christmas(2026, 12, 25, 20, 48, 45);

    // A clock that stands still, and holds what a test puts in it.
    struct FakeClock
    {
        int Error;
        rtc_time Time;
    };

    FakeClock fake;

    int SetTime(const struct device*, const struct rtc_time* time)
    {
        if(fake.Error == 0)
        {
            fake.Time = *time;
        }

        return fake.Error;
    }

    int GetTime(const struct device*, struct rtc_time* time)
    {
        if(fake.Error == 0)
        {
            *time = fake.Time;
        }

        return fake.Error;
    }

    int FailToStart(const struct device*)
    {
        return -EIO;
    }

    DEVICE_API(rtc, api) = { .set_time = SetTime, .get_time = GetTime };

    DEVICE_DEFINE(fake_clock, "fake_clock", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, 0, &api);
    DEVICE_DEFINE(broken_clock, "broken_clock", FailToStart, nullptr, nullptr, nullptr, POST_KERNEL, 0, &api);

    constexpr RealTimeClock Fake(DEVICE_GET(fake_clock));
    constexpr RealTimeClock Broken(DEVICE_GET(broken_clock));

    // Zephyr's own, which counts as a real one does.
    constexpr RealTimeClock Emulated(DEVICE_DT_GET(DT_ALIAS(rtc)));

    void ResetFake(void*)
    {
        fake = {};
    }
}

ZTEST_SUITE(real_time_clock, nullptr, nullptr, ResetFake, nullptr, nullptr);

ZTEST(real_time_clock, test_has_no_time_until_set_and_then_keeps_it)
{
    auto time = DateTime::UnixEpoch();

    zassert_equal(Emulated.GetTime(time), ReturnCode::InvalidData);
    zassert_true(time == DateTime::UnixEpoch());

    constexpr DateTime lastSecond(2027, 12, 31, 23, 59, 59);

    zassert_equal(Emulated.SetTime(lastSecond), ReturnCode::Success);
    zassert_equal(Emulated.GetTime(time), ReturnCode::Success);
    zassert_true(time == lastSecond);

    Clock::Sleep(TimeSpan::FromSeconds(3));

    zassert_equal(Emulated.GetTime(time), ReturnCode::Success);
    zassert_within(time.ToUnixTimeSeconds(), DateTime(2028, 1, 1, 0, 0, 2).ToUnixTimeSeconds(), 1);
}

ZTEST(real_time_clock, test_sets_every_field)
{
    zassert_equal(Fake.SetTime(Christmas + TimeSpan::FromMilliseconds(250)), ReturnCode::Success);

    zassert_equal(fake.Time.tm_year, 126);
    zassert_equal(fake.Time.tm_mon, 11);
    zassert_equal(fake.Time.tm_mday, 25);
    zassert_equal(fake.Time.tm_hour, 20);
    zassert_equal(fake.Time.tm_min, 48);
    zassert_equal(fake.Time.tm_sec, 45);
    zassert_equal(fake.Time.tm_nsec, 250000000);
    zassert_equal(fake.Time.tm_wday, 5);
    zassert_equal(fake.Time.tm_yday, -1);
    zassert_equal(fake.Time.tm_isdst, -1);
}

ZTEST(real_time_clock, test_reads_a_fraction_of_a_second)
{
    DateTime time;

    zassert_equal(Fake.SetTime(Christmas), ReturnCode::Success);
    fake.Time.tm_nsec = 999999999;

    zassert_equal(Fake.GetTime(time), ReturnCode::Success);
    zassert_equal(time.GetTicks(), Christmas.GetTicks() + DateTime::TicksPerSecond - 1);
}

ZTEST(real_time_clock, test_a_date_that_doesnt_exist_is_no_time)
{
    auto time = Christmas;

    // All of a chip's registers at zero read as month -1.
    fake.Time.tm_year = 100;
    fake.Time.tm_mon = -1;

    zassert_equal(Fake.GetTime(time), ReturnCode::InvalidData);
    zassert_true(time == Christmas);
}

ZTEST(real_time_clock, test_errors_come_back)
{
    auto time = Christmas;

    fake.Error = -EIO;
    zassert_equal(Fake.GetTime(time), ReturnCode::IoError);
    zassert_equal(Fake.SetTime(Christmas), ReturnCode::IoError);

    // What a driver says of a year that its chip can't hold.
    fake.Error = -EINVAL;
    zassert_equal(Fake.SetTime(DateTime(2100, 1, 1)), ReturnCode::InvalidArgument);

    zassert_true(time == Christmas);
}

ZTEST(real_time_clock, test_a_device_that_didnt_start_is_refused)
{
    DateTime time;

    zassert_equal(Broken.GetTime(time), ReturnCode::InvalidState);
    zassert_equal(Broken.SetTime(Christmas), ReturnCode::InvalidState);
}
