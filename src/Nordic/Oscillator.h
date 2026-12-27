#pragma once

#if !defined(CONFIG_HAS_NRFX)
#error "Oscillator.h exposes an nRF TIMER event for (D)PPI; this SoC has no equivalent"
#endif

#include "EventHandler.h"
#include "ErrorConverter.h"
#include "Clock.h"
#include "Work.h"
#include "EventAddress.h"
#include "TimerTicks.h"
#include <nrfx_timer.h>

namespace ZCore
{

class Oscillator
{
public:
    Oscillator(nrfx_timer_t timer) : _timer(timer)
    {
    }

    // If it's running, starts it over with the new period.
    ReturnCode Start(TimeSpan period)
    {
        uint32_t ticks = 0;
        auto rc = TimerTicks::FromPeriod(period, NRFX_TIMER_BASE_FREQUENCY_GET(&_timer), ticks);
        CHECK_RETURN_CODE(rc);

        rc = Initialize();
        CHECK_RETURN_CODE(rc);

        if (nrfx_timer_is_enabled(&_timer))
        {
            nrfx_timer_disable(&_timer);
        }

        nrfx_timer_extended_compare(&_timer, NRF_TIMER_CC_CHANNEL0, ticks, 
            NRF_TIMER_SHORT_COMPARE0_CLEAR_MASK, false);

        nrfx_timer_enable(&_timer);

        return ReturnCode::Success;
    }

    ReturnCode Stop()
    {
        if (_initialized)
        {
            nrfx_timer_disable(&_timer);
        }

        return ReturnCode::Success;
    }

    EventAddress GetTickEventAddress()
    {
        auto addressValue = nrfx_timer_compare_event_address_get(&_timer, NRF_TIMER_CC_CHANNEL0);
        return EventAddress(addressValue);
    }
    

private:
    nrfx_timer_t _timer;
    bool _initialized = false;

    ReturnCode Initialize()
    {
        if (_initialized)
        {
            return ReturnCode::Success;
        }

        auto rc = Clock::EnableExternalOscillator();
        CHECK_RETURN_CODE(rc);

        nrfx_timer_config_t config = 
        {
            .frequency = NRF_TIMER_BASE_FREQUENCY_GET(_timer.p_reg),
            .mode = NRF_TIMER_MODE_TIMER,
            .bit_width = NRF_TIMER_BIT_WIDTH_32,
            .interrupt_priority = NRFX_TIMER_DEFAULT_CONFIG_IRQ_PRIORITY,
            .p_context = this
        };

        auto err = nrfx_timer_init(&_timer, &config, nullptr);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        nrfx_timer_clear(&_timer);

        _initialized = true;

        return ReturnCode::Success;
    }
};

}
