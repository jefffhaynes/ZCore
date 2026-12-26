#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/ztest.h>
#include "Watchdog.h"

using namespace ZCore;

namespace
{
    struct FakeWatchdog
    {
        bool CanPause;
        int SetupError;
        bool IsSetUp;
        uint8_t Options;
        uint32_t Timeouts;
        uint32_t Feeds;
        int FedChannel;
    };

    FakeWatchdog fake;

    int Setup(const struct device*, uint8_t options)
    {
        if(fake.SetupError != 0)
        {
            return fake.SetupError;
        }

        if(!fake.CanPause && (options & WDT_OPT_PAUSE_HALTED_BY_DBG) != 0)
        {
            return -ENOTSUP;
        }

        fake.IsSetUp = true;
        fake.Options = options;
        return 0;
    }

    int Disable(const struct device*)
    {
        return -EPERM;
    }

    int InstallTimeout(const struct device*, const struct wdt_timeout_cfg*)
    {
        return fake.Timeouts++;
    }

    int Feed(const struct device*, int channel)
    {
        fake.Feeds++;
        fake.FedChannel = channel;
        return 0;
    }

    DEVICE_API(wdt, api) = { Setup, Disable, InstallTimeout, Feed };

    DEVICE_DEFINE(fake_watchdog, "fake_watchdog", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, 0, &api);

    Watchdog Create()
    {
        return Watchdog(DEVICE_GET(fake_watchdog), TimeSpan::FromSeconds(1));
    }

    void ResetFake(void*)
    {
        fake = {};
        fake.CanPause = true;
    }
}

ZTEST_SUITE(watchdog, nullptr, nullptr, ResetFake, nullptr, nullptr);

ZTEST(watchdog, test_pauses_under_a_debugger)
{
    auto watchdog = Create();

    zassert_equal(watchdog.Start(), ReturnCode::Success);
    zassert_equal(fake.Options, WDT_OPT_PAUSE_HALTED_BY_DBG);
    zassert_equal(fake.Timeouts, 1);
    zassert_equal(fake.Feeds, 1);
}

ZTEST(watchdog, test_starts_where_it_cant_pause)
{
    fake.CanPause = false;
    auto watchdog = Create();

    zassert_equal(watchdog.Start(), ReturnCode::Success);
    zassert_true(fake.IsSetUp);
    zassert_equal(fake.Options, 0);
    zassert_equal(fake.Timeouts, 1);
    zassert_equal(fake.Feeds, 1);
}

ZTEST(watchdog, test_other_errors_fail_the_start)
{
    fake.SetupError = -ENOMEM;
    auto watchdog = Create();

    zassert_equal(watchdog.Start(), ReturnCode::OutOfMemory);
    zassert_false(fake.IsSetUp);
    zassert_equal(fake.Feeds, 0);
}

ZTEST(watchdog, test_a_start_tried_again_leaves_no_timeout_unfed)
{
    fake.SetupError = -EIO;
    auto watchdog = Create();

    zassert_equal(watchdog.Start(), ReturnCode::IoError);
    zassert_equal(watchdog.Feed(), ReturnCode::Success);
    zassert_equal(fake.Feeds, 0, "fed one that hasn't started");

    fake.SetupError = 0;
    zassert_equal(watchdog.Start(), ReturnCode::Success);
    zassert_true(fake.IsSetUp);
    zassert_equal(fake.Timeouts, 1, "installed %u timeouts", fake.Timeouts);
    zassert_equal(fake.Feeds, 1);
    zassert_equal(fake.FedChannel, 0);

    zassert_equal(watchdog.Start(), ReturnCode::Success);
    zassert_equal(watchdog.Feed(), ReturnCode::Success);
    zassert_equal(fake.Timeouts, 1);
    zassert_equal(fake.Feeds, 2);
}
