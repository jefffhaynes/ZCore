#pragma once

#include <zephyr/drivers/watchdog.h>

#include "Device.h"
#include "ErrorConverter.h"
#include "TimeSpan.h"

namespace ZCore
{

// Resets the SoC unless Feed() comes within the timeout. On some SoCs (nRF, for one) it keeps
// counting through a soft reset, so the bootloader has to feed it too.
class Watchdog : public Device
{
public:
    constexpr Watchdog(const struct device* device, TimeSpan timeout) :
        Device(device), _timeout(timeout)
    {
    }

    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;
    Watchdog(Watchdog&&) = delete;
    Watchdog& operator=(Watchdog&&) = delete;

    ReturnCode Start()
    {
        if(_started)
        {
            return ReturnCode::Success;
        }

        auto rc = FailIfNotReady();
        CHECK_RETURN_CODE(rc);

        rc = InstallTimeout();
        CHECK_RETURN_CODE(rc);

        auto err = wdt_setup(GetDevice(), WDT_OPT_PAUSE_HALTED_BY_DBG);

        if(err == -ENOTSUP)
        {
            err = wdt_setup(GetDevice(), 0);
        }

        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _started = true;

        return Feed();
    }

    // A no-op until Start().
    ReturnCode Feed()
    {
        if(!_started)
        {
            return ReturnCode::Success;
        }

        auto err = wdt_feed(GetDevice(), _channel);
        return ErrorConverter::Convert(err);
    }

private:
    TimeSpan _timeout;
    int _channel = -1;
    bool _started = false;

    ReturnCode InstallTimeout()
    {
        // A second timeout, installed by a Start that's tried again, would never be fed.
        if(_channel >= 0)
        {
            return ReturnCode::Success;
        }

        wdt_timeout_cfg config = {};
        config.window.max = static_cast<uint32_t>(_timeout.ToMilliseconds());
        config.flags = WDT_FLAG_RESET_SOC;

        auto channel = wdt_install_timeout(GetDevice(), &config);
        auto rc = ErrorConverter::Convert(channel);
        CHECK_RETURN_CODE(rc);

        _channel = channel;

        return ReturnCode::Success;
    }
};

}
