#include <initializer_list>
#include <limits>
#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "ThreadWatchdog.h"
#include "TimerStartDelay.h"

namespace
{
    constexpr TimeSpan Step = TimeSpan::FromMilliseconds(100);
    constexpr TimeSpan Timeout = TimeSpan::FromMilliseconds(300);
    constexpr TimeSpan PastTimeout = TimeSpan::FromMilliseconds(500);
    constexpr TimeSpan NeverInATest = TimeSpan::FromMinutes(10);

    // Notes what the task watchdog did with it.
    struct FakeHardware
    {
        int InstallError;
        uint32_t Timeouts;
        uint32_t Window;
        uint8_t Flags;
        uint32_t Setups;
        uint8_t Options;
        uint32_t Feeds;
    };

    FakeHardware hardware;

    int Setup(const struct device*, uint8_t options)
    {
        hardware.Setups++;
        hardware.Options = options;
        return 0;
    }

    int Disable(const struct device*)
    {
        return -EPERM;
    }

    int InstallTimeout(const struct device*, const struct wdt_timeout_cfg* config)
    {
        if(hardware.InstallError != 0)
        {
            return hardware.InstallError;
        }

        hardware.Window = config->window.max;
        hardware.Flags = config->flags;
        return hardware.Timeouts++;
    }

    int Feed(const struct device*, int)
    {
        hardware.Feeds++;
        return 0;
    }

    int FailToStart(const struct device*)
    {
        return -EIO;
    }

    DEVICE_API(wdt, hardwareApi) = { Setup, Disable, InstallTimeout, Feed };

    DEVICE_DEFINE(fake_thread_watchdog, "fake_thread_watchdog", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, 0,
        &hardwareApi);

    // Not ready.
    DEVICE_DEFINE(broken_thread_watchdog, "broken_thread_watchdog", FailToStart, nullptr, nullptr, nullptr,
        POST_KERNEL, 0, &hardwareApi);

    uint32_t hangs;
    uint32_t restarts;
    uint32_t restartsBeforeFirstHang;
    bool wasToldInInterrupt;
    String hung;

    ReturnCode OnHung(StringLiteral thread, void*)
    {
        if(hangs == 0)
        {
            restartsBeforeFirstHang = restarts;
            wasToldInInterrupt = k_is_in_isr();
        }

        hung = thread;
        hangs++;

        // Mustn't keep the SoC from restarting.
        return ReturnCode::InvalidOperation;
    }

    // Returns, so that the tests go on.
    void CountRestart()
    {
        restarts++;
    }

    void ResetCounts(void*)
    {
        hangs = 0;
        restarts = 0;
        restartsBeforeFirstHang = 0;
        wasToldInInterrupt = false;
        hung = String();
    }

    // The watchdog starts only once, so what comes before that is checked here.
    void* StartOnce()
    {
        ResetCounts(nullptr);

        ThreadWatchdog::Channel early("early", Timeout);
        zassert_equal(early.Feed(), ReturnCode::Success, "a feed before the start");

        zassert_equal(ThreadWatchdog::Hung.Subscribe(OnHung), ReturnCode::Success);

        zassert_equal(ThreadWatchdog::Start(DEVICE_GET(fake_thread_watchdog), nullptr), ReturnCode::NullArgument);
        zassert_equal(ThreadWatchdog::Start(DEVICE_GET(broken_thread_watchdog), CountRestart),
            ReturnCode::InvalidState, "hardware that isn't ready");

        hardware.InstallError = -EINVAL;
        zassert_equal(ThreadWatchdog::Start(DEVICE_GET(fake_thread_watchdog), CountRestart),
            ReturnCode::InvalidArgument, "hardware that refuses the timeout");
        hardware.InstallError = 0;

        // Zephyr still has the hardware, so this would start it with no timeout.
        zassert_equal(ThreadWatchdog::Start(nullptr, CountRestart), ReturnCode::InvalidState,
            "without the hardware that refused");

        zassert_equal(ThreadWatchdog::Start(DEVICE_GET(fake_thread_watchdog), CountRestart), ReturnCode::Success,
            "after starts that failed");
        zassert_equal(ThreadWatchdog::Start(DEVICE_GET(fake_thread_watchdog), CountRestart),
            ReturnCode::InvalidState, "a second start");
        zassert_equal(ThreadWatchdog::Start(), ReturnCode::InvalidState, "a second start, without hardware");

        zassert_equal(hardware.Timeouts, 1);
        zassert_equal(hardware.Window, CONFIG_TASK_WDT_MIN_TIMEOUT + CONFIG_TASK_WDT_HW_FALLBACK_DELAY);
        zassert_equal(hardware.Flags, WDT_FLAG_RESET_SOC);

        // The feed before the start didn't count.
        Clock::Sleep(PastTimeout);
        zassert_equal(hangs, 0, "watched from a feed before the start");
        zassert_equal(hardware.Setups, 0, "hardware started with no thread to watch");

        return nullptr;
    }
}

ZTEST_SUITE(thread_watchdog, nullptr, StartOnce, ResetCounts, nullptr, nullptr);

ZTEST(thread_watchdog, test_a_thread_that_hangs_is_named)
{
    ThreadWatchdog::Channel first("first", PastTimeout);
    ThreadWatchdog::Channel second("second", Timeout);

    // The second hasn't fed yet, so it isn't watched.
    for(uint32_t i = 0; i < 10; i++)
    {
        zassert_equal(first.Feed(), ReturnCode::Success);
        Clock::Sleep(Step);
    }

    for(uint32_t i = 0; i < 10; i++)
    {
        zassert_equal(first.Feed(), ReturnCode::Success);
        zassert_equal(second.Feed(), ReturnCode::Success);
        Clock::Sleep(Step);
    }

    zassert_equal(hangs, 0);
    zassert_equal(restarts, 0);

    for(uint32_t i = 0; i < 4; i++)
    {
        zassert_equal(first.Feed(), ReturnCode::Success);
        Clock::Sleep(Step);
    }

    zassert_true(hangs > 0);
    zassert_true(hung == String("second"));
    zassert_true(wasToldInInterrupt);
}

ZTEST(thread_watchdog, test_a_feed_that_meets_the_timer_hangs_nothing)
{
    constexpr auto HardwareFeed = TimeSpan::FromMilliseconds(CONFIG_TASK_WDT_MIN_TIMEOUT);
    constexpr auto NearTimeout = HardwareFeed + TimeSpan::FromMilliseconds(50);

    ThreadWatchdog::Channel near("near its timeout", NearTimeout);
    ThreadWatchdog::Channel far("far from it", NeverInATest);

    // Only a feed after the first one can be interrupted.
    zassert_equal(far.Feed(), ReturnCode::Success);

    auto start = Clock::GetUptime();
    zassert_equal(near.Feed(), ReturnCode::Success);
    Clock::Sleep(HardwareFeed - TimeSpan::FromMilliseconds(40));

    // Zephyr's timer is still set to feed the hardware. It expires once this feed has named `near` as the
    // next to time out, but before the feed sets the timer for it.
    TimerStartDelay::Before = 60000;
    zassert_equal(far.Feed(), ReturnCode::Success);

    auto elapsed = Clock::GetUptime() - start;
    zassert_true(elapsed > HardwareFeed && elapsed < NearTimeout, "the timer didn't expire during the feed");
    zassert_equal(hangs, 0, "named a thread that still had time");

    // And it's still watched.
    Clock::Sleep(PastTimeout);
    zassert_true(hangs > 0);
    zassert_true(hung == String("near its timeout"));
}

ZTEST(thread_watchdog, test_the_restart_follows_the_name)
{
    ThreadWatchdog::Channel channel("hung", Timeout);

    zassert_equal(channel.Feed(), ReturnCode::Success);
    Clock::Sleep(PastTimeout);

    zassert_true(hangs > 0);
    zassert_equal(restartsBeforeFirstHang, 0, "restarted before it said which thread");
    zassert_true(restarts > 0, "a subscriber that failed kept it from restarting");
}

ZTEST(thread_watchdog, test_a_stopped_channel_isnt_watched)
{
    ThreadWatchdog::Channel channel("stopped", Timeout);

    zassert_equal(channel.Feed(), ReturnCode::Success);
    channel.Stop();
    channel.Stop();

    Clock::Sleep(PastTimeout);
    zassert_equal(hangs, 0);

    // Watched again from its next feed.
    zassert_equal(channel.Feed(), ReturnCode::Success);
    Clock::Sleep(PastTimeout);

    zassert_true(hangs > 0);
    zassert_true(hung == String("stopped"));
}

ZTEST(thread_watchdog, test_a_channel_that_ends_isnt_watched)
{
    {
        ThreadWatchdog::Channel channel("ended", Timeout);
        zassert_equal(channel.Feed(), ReturnCode::Success);
    }

    Clock::Sleep(PastTimeout);
    zassert_equal(hangs, 0);
}

ZTEST(thread_watchdog, test_a_channel_too_many_is_refused)
{
    static_assert(CONFIG_TASK_WDT_CHANNELS == 4, "This test fills four channels");

    ThreadWatchdog::Channel one("one", NeverInATest);
    ThreadWatchdog::Channel two("two", NeverInATest);
    ThreadWatchdog::Channel three("three", NeverInATest);
    ThreadWatchdog::Channel four("four", NeverInATest);
    ThreadWatchdog::Channel five("five", NeverInATest);

    zassert_equal(one.Feed(), ReturnCode::Success);
    zassert_equal(two.Feed(), ReturnCode::Success);
    zassert_equal(three.Feed(), ReturnCode::Success);
    zassert_equal(four.Feed(), ReturnCode::Success);
    zassert_equal(five.Feed(), ReturnCode::OutOfMemory);
    zassert_equal(five.Feed(), ReturnCode::OutOfMemory, "asked again");

    // A stop makes room.
    one.Stop();
    zassert_equal(five.Feed(), ReturnCode::Success);
    zassert_equal(one.Feed(), ReturnCode::OutOfMemory);
}

ZTEST(thread_watchdog, test_a_timeout_it_cant_keep_is_refused)
{
    // Zephyr counts milliseconds in 32 bits: under 50 days.
    for(auto timeout : { TimeSpan::Zero(), TimeSpan::FromMilliseconds(-1), TimeSpan::FromDays(50),
        TimeSpan::PositiveInfinity(), TimeSpan::FromSeconds(std::numeric_limits<double>::quiet_NaN()) })
    {
        ThreadWatchdog::Channel channel("refused", timeout);
        zassert_equal(channel.Feed(), ReturnCode::InvalidArgument);
    }

    // Under a millisecond becomes a whole one.
    for(auto timeout : { TimeSpan::FromDays(49), TimeSpan::FromMicroseconds(1) })
    {
        ThreadWatchdog::Channel channel("kept", timeout);
        zassert_equal(channel.Feed(), ReturnCode::Success);
    }
}

ZTEST(thread_watchdog, test_the_hardware_watchdog_is_fed)
{
    ThreadWatchdog::Channel channel("fed", Timeout);
    zassert_equal(channel.Feed(), ReturnCode::Success);

    zassert_equal(hardware.Setups, 1, "started with the first channel, and only then");
    zassert_equal(hardware.Options, WDT_OPT_PAUSE_HALTED_BY_DBG);

    auto feeds = hardware.Feeds;
    zassert_equal(channel.Feed(), ReturnCode::Success);
    zassert_true(hardware.Feeds > feeds, "not fed with a thread's feed");

    // Zephyr feeds it between a thread's feeds too.
    feeds = hardware.Feeds;
    Clock::Sleep(TimeSpan::FromMilliseconds(2 * CONFIG_TASK_WDT_MIN_TIMEOUT));
    zassert_true(hardware.Feeds > feeds, "not fed between a thread's feeds");
    zassert_equal(hangs, 0);
}
