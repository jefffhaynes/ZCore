#include <initializer_list>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/ztest.h>
#include "Pwm.h"

using namespace ZCore;

namespace
{
    constexpr uint32_t Channel = 2;

    struct Output
    {
        uint64_t CyclesPerSecond;
        uint32_t Period;
        uint32_t Pulse;
        uint32_t Sets;
    };

    Output output;

    int SetCycles(const struct device*, uint32_t channel, uint32_t period, uint32_t pulse, pwm_flags_t)
    {
        zassert_equal(channel, Channel);
        output.Period = period;
        output.Pulse = pulse;
        output.Sets++;
        return 0;
    }

    int GetCyclesPerSecond(const struct device*, uint32_t, uint64_t* cycles)
    {
        *cycles = output.CyclesPerSecond;
        return 0;
    }

    DEVICE_API(pwm, api) =
    {
        .set_cycles = SetCycles,
        .get_cycles_per_sec = GetCyclesPerSecond,
    };

    DEVICE_DEFINE(output, "output", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, CONFIG_PWM_INIT_PRIORITY, &api);

    Pwm Create(uint32_t period)
    {
        return Pwm(pwm_dt_spec{ .dev = DEVICE_GET(output), .channel = Channel, .period = period, .flags = 0 });
    }

    void Reset(void*)
    {
        output = {};
        output.CyclesPerSecond = 16000000;
    }
}

ZTEST_SUITE(pwm, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(pwm, test_a_duty_cycle_is_a_share_of_the_period)
{
    auto pwm = Create(PWM_USEC(50));

    zassert_equal(pwm.SetDutyCycle(0.25F), ReturnCode::Success);
    zassert_equal(output.Period, 800);
    zassert_equal(output.Pulse, 200);

    zassert_equal(pwm.SetDutyCycle(0), ReturnCode::Success);
    zassert_equal(output.Pulse, 0);

    zassert_equal(pwm.SetDutyCycle(1), ReturnCode::Success);
    zassert_equal(output.Pulse, 800);
}

ZTEST(pwm, test_a_duty_cycle_out_of_range_is_clamped)
{
    auto pwm = Create(PWM_USEC(50));

    zassert_equal(pwm.SetDutyCycle(1.5F), ReturnCode::Success);
    zassert_equal(output.Pulse, output.Period);
    zassert_equal(pwm.DutyCycle(), 1);

    zassert_equal(pwm.SetDutyCycle(-1), ReturnCode::Success);
    zassert_equal(output.Pulse, 0);
}

// Up to 100 ms, by which a float is up to 4 ns out.
ZTEST(pwm, test_all_of_any_period_is_the_whole_period)
{
    auto pwm = Create(PWM_USEC(50));

    // To see every nanosecond.
    output.CyclesPerSecond = NSEC_PER_SEC;

    zassert_equal(pwm.SetDutyCycle(1), ReturnCode::Success);

    for(uint32_t period = 1000; period < 100000000; period += 99991)
    {
        zassert_equal(pwm.SetPeriod(TimeSpan::FromNanoseconds(period)), ReturnCode::Success, "at %u ns", period);
        zassert_equal(output.Period, period);
        zassert_equal(output.Pulse, period);
    }
}

ZTEST(pwm, test_a_pulse_is_to_the_nearest_nanosecond)
{
    auto pwm = Create(PWM_MSEC(20));

    output.CyclesPerSecond = NSEC_PER_SEC;

    for(uint32_t microseconds : { 500, 1000, 1500, 1501, 2000 })
    {
        zassert_equal(pwm.SetPulseWidth(TimeSpan::FromMicroseconds(microseconds)), ReturnCode::Success);
        zassert_within(output.Pulse, microseconds * 1000, 1, "%u ns for %u us", output.Pulse, microseconds);
    }
}

ZTEST(pwm, test_a_period_can_change)
{
    auto pwm = Create(PWM_USEC(50));

    zassert_equal(pwm.SetDutyCycle(0.5F), ReturnCode::Success);
    zassert_equal(pwm.SetPeriod(TimeSpan::FromMicroseconds(100)), ReturnCode::Success);
    zassert_equal(output.Period, 1600);
    zassert_equal(output.Pulse, 800);
    zassert_true(pwm.Period() == TimeSpan::FromMicroseconds(100));
}

ZTEST(pwm, test_a_period_zephyr_cannot_take_is_out_of_range)
{
    auto pwm = Create(PWM_USEC(50));

    // Slow enough for the longest period's cycles to fit.
    output.CyclesPerSecond = 1000000;

    zassert_equal(pwm.SetPeriod(TimeSpan::FromSeconds(4.29)), ReturnCode::Success);
    zassert_equal(output.Period, 4290000);

    for(auto period : { TimeSpan::FromSeconds(4.3), TimeSpan::FromSeconds(5), TimeSpan::PositiveInfinity(),
        TimeSpan::FromSeconds(-1) })
    {
        zassert_equal(pwm.SetPeriod(period), ReturnCode::OutOfRange);
    }

    zassert_equal(output.Sets, 1);
    zassert_true(pwm.Period() == TimeSpan::FromSeconds(4.29), "kept a period it refused");
}
