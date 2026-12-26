#pragma once

#include "TimeSpan.h"
#include "ErrorConverter.h"
#include "TimeHelper.h"

#include <zephyr/kernel.h>
#include <zephyr/drivers/clock_control.h>

#if defined(CONFIG_HAS_NRFX)
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#endif

namespace ZCore
{

class Clock
{
public:
    static TimeSpan GetUptime()
    {
        auto microseconds = k_ticks_to_us_floor64(k_uptime_ticks());
        return TimeSpan::FromMicroseconds(microseconds);
    }

    static void Sleep(TimeSpan duration)
    {
        auto timeout = TimeHelper::ToTimeout(duration);
        k_sleep(timeout);
    }

    static ReturnCode EnableExternalOscillator()
    {
#if defined(CONFIG_HAS_NRFX)
        struct onoff_client clk_cli;
        sys_notify_init_spinwait(&clk_cli.notify);

        auto err = RequestHighFrequencyClock(clk_cli);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);
    
        do 
        {
            int res = 0;
            err = sys_notify_fetch_result(&clk_cli.notify, &res);
            rc = ErrorConverter::Convert(err);

            if (rc == ReturnCode::Success)
            {
                rc = ErrorConverter::Convert(res);
                CHECK_RETURN_CODE(rc);
            }

        } while (rc == ReturnCode::Busy);
    
        return rc;
#else
        // Elsewhere the clock tree comes from devicetree and is running before main().
        return ReturnCode::Success;
#endif
    }

#if defined(CONFIG_HAS_NRFX)
private:
    static int RequestHighFrequencyClock(struct onoff_client& client)
    {
#if defined(CONFIG_CLOCK_CONTROL_NRF)
        return onoff_request(z_nrf_clock_control_get_onoff(CLOCK_CONTROL_NRF_SUBSYS_HF), &client);
#elif DT_HAS_COMPAT_STATUS_OKAY(nordic_nrf_clock_hfclk)
        return nrf_clock_control_request(DEVICE_DT_GET_ONE(nordic_nrf_clock_hfclk), nullptr, &client);
#elif DT_HAS_COMPAT_STATUS_OKAY(nordic_nrf_clock_xo)
        return nrf_clock_control_request(DEVICE_DT_GET_ONE(nordic_nrf_clock_xo), nullptr, &client);
#else
        return -ENOTSUP;
#endif
    }
#endif
};

}
