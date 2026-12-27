#pragma once

#if !defined(CONFIG_HAS_NRFX)
#error "EventGenerator.h uses Nordic's EGU; this SoC has no equivalent"
#endif

#include "ErrorConverter.h"
#include "TaskAddress.h"
#include "EventAddress.h"
#include <nrfx_egu.h>

namespace ZCore
{

class EventGenerator
{
public:
    EventGenerator()
    {
    }

    ReturnCode Initialize()
    {
        if (_initialized)
        {
            return ReturnCode::Success;
        }

        auto err = nrfx_egu_init(&_egu, NRFX_EGU_DEFAULT_CONFIG_IRQ_PRIORITY, nullptr, nullptr);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _initialized = true;

        return ReturnCode::Success;
    }

    EventAddress GetEventAddress(nrf_egu_event_t event = NRF_EGU_EVENT_TRIGGERED0)
    {
        auto addressValue = nrfx_egu_event_address_get(&_egu, event);
        return EventAddress(addressValue);
    }

    ReturnCode Trigger(nrf_egu_event_t event = NRF_EGU_EVENT_TRIGGERED0)
    {
        // An event is its register's offset, and nrfx wants its index.
        nrfx_egu_trigger(&_egu, (event - NRF_EGU_EVENT_TRIGGERED0) / sizeof(uint32_t));
        return ReturnCode::Success;
    }

private:
    // One for all of them, as the hardware is.
    static inline bool _initialized = false;

#if NRFX_RELEASE_VER_MAJOR >= 4
    static inline nrfx_egu_t _egu = NRFX_EGU_INSTANCE(NRF_EGU0);
#else
    static inline const nrfx_egu_t _egu = NRFX_EGU_INSTANCE(0);
#endif
};

}
