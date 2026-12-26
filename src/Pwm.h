
#pragma once

#include "TimeSpan.h"
#include "Range.h"
#include "ErrorConverter.h"

#include <cmath>
#include <limits>

#include <zephyr/kernel.h>
#include <zephyr/drivers/pwm.h>

namespace ZCore
{

class Pwm
{
public:
    constexpr Pwm(pwm_dt_spec pwm)
        : _pwm(pwm), _period(TimeSpan::FromNanoseconds(pwm.period)), _dutyCycle(0.0f)
    {
    }

    constexpr TimeSpan Period() const { return _period; }
    constexpr float DutyCycle() const { return _dutyCycle; }

    // Up to about 4.29 s, all that Zephyr's API takes.
    ReturnCode SetPeriod(const TimeSpan& period)
    {
        auto nanoseconds = std::round(period.ToNanoseconds());

        if(!(nanoseconds >= 0 && nanoseconds <= std::numeric_limits<uint32_t>::max()))
        {
            return ReturnCode::OutOfRange;
        }

        _period = period;
        return Apply();
    }

    ReturnCode SetDutyCycle(float dutyCycle)
    {
        _dutyCycle = Range<float>::ZeroToOne.Clamp(dutyCycle);
        return Apply();
    }

    // Absolute pulse width within the current period (e.g. servo-style timing).
    ReturnCode SetPulseWidth(const TimeSpan& pulse)
    {
        auto fraction = pulse.ToNanoseconds() / _period.ToNanoseconds();
        return SetDutyCycle(static_cast<float>(fraction));
    }

private:
    ReturnCode Apply()
    {
        // In double, as a float can round a long pulse to more than its period, which Zephyr refuses.
        auto period = std::round(_period.ToNanoseconds());
        auto pulse = std::round(static_cast<double>(_dutyCycle) * period);
        auto err = pwm_set_dt(&_pwm, static_cast<uint32_t>(period), static_cast<uint32_t>(pulse));
        return ErrorConverter::Convert(err);
    }

    pwm_dt_spec _pwm;
    TimeSpan _period;
    float _dutyCycle;
};

}
