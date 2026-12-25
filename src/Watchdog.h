#pragma once

#include <zephyr/drivers/watchdog.h>

#include "Device.h"
#include "ErrorConverter.h"
#include "TimeSpan.h"

// Resets the SoC unless Feed() comes within the timeout. On some SoCs (nRF, for one) it keeps
// counting through a soft reset, so the bootloader has to feed it too.
// ThreadWatchdog watches several threads.
class Watchdog : public Device
{
public:
    constexpr Watchdog(const struct device* device, TimeSpan timeout) :
        Device(device), _timeout(timeout)
    {
    }

    ReturnCode Start()
    {
        if(_channel >= 0)
        {
            return ReturnCode::Success;
        }

        auto rc = FailIfNotReady();
        CHECK_RETURN_CODE(rc);

        wdt_timeout_cfg config = {};
        config.window.max = static_cast<uint32_t>(_timeout.ToMilliseconds());
        config.flags = WDT_FLAG_RESET_SOC;

        auto channel = wdt_install_timeout(GetDevice(), &config);
        rc = ErrorConverter::Convert(channel);
        CHECK_RETURN_CODE(rc);

        auto err = wdt_setup(GetDevice(), WDT_OPT_PAUSE_HALTED_BY_DBG);

        if(err == -ENOTSUP)
        {
            err = wdt_setup(GetDevice(), 0);
        }

        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _channel = channel;

        return Feed();
    }

    // A no-op until Start().
    ReturnCode Feed()
    {
        if(_channel < 0)
        {
            return ReturnCode::Success;
        }

        auto err = wdt_feed(GetDevice(), _channel);
        return ErrorConverter::Convert(err);
    }

private:
    TimeSpan _timeout;
    int _channel = -1;
};
