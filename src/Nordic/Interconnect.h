#pragma once

#if !defined(CONFIG_HAS_NRFX)
#error "Interconnect.h routes events to tasks over Nordic's (D)PPI; this SoC has no equivalent"
#endif

#include "ErrorConverter.h"
#include "EventAddress.h"
#include "TaskAddress.h"
#include <helpers/nrfx_gppi.h>

namespace ZCore
{

class InterconnectChannel
{
public:
    ReturnCode Connect(EventAddress event, TaskAddress task)
    {
        auto rc = Initialize(event.GetAddress(), task.GetAddress());
        CHECK_RETURN_CODE(rc);

        rc = Attach(event);
        CHECK_RETURN_CODE(rc);

        return Attach(task);
    }

    ReturnCode Connect(EventAddress event)
    {
        auto rc = Initialize(event.GetAddress(), event.GetAddress());
        CHECK_RETURN_CODE(rc);

        return Attach(event);
    }

    ReturnCode Connect(TaskAddress task)
    {
        auto rc = Initialize(task.GetAddress(), task.GetAddress());
        CHECK_RETURN_CODE(rc);

        return Attach(task);
    }

    ReturnCode Enable()
    {
        SetEnabled(true);
        return ReturnCode::Success;
    }

    ReturnCode Disable()
    {
        SetEnabled(false);
        return ReturnCode::Success;
    }

private:
    bool _initialized = false;
    bool _enabled = false;

    // Where a chip has several DPPI domains, what the channel first connects decides which it can reach.
    ReturnCode Initialize(uint32_t producer, uint32_t consumer)
    {
        if (_initialized)
        {
            return ReturnCode::Success;
        }

        auto rc = Allocate(producer, consumer);
        CHECK_RETURN_CODE(rc);

        _initialized = true;
        SetEnabled(_enabled);

        return ReturnCode::Success;
    }

    void SetEnabled(bool enabled)
    {
        _enabled = enabled;

        if (_initialized)
        {
            Apply();
        }
    }

#if NRFX_RELEASE_VER_MAJOR >= 4
    nrfx_gppi_handle_t _channel;

    ReturnCode Allocate(uint32_t producer, uint32_t consumer)
    {
        auto err = nrfx_gppi_domain_conn_alloc(nrfx_gppi_domain_id_get(producer), nrfx_gppi_domain_id_get(consumer),
            &_channel);
        return ErrorConverter::Convert(err);
    }

    ReturnCode Attach(EventAddress event)
    {
        return ErrorConverter::Convert(nrfx_gppi_ep_attach(event.GetAddress(), _channel));
    }

    ReturnCode Attach(TaskAddress task)
    {
        return ErrorConverter::Convert(nrfx_gppi_ep_attach(task.GetAddress(), _channel));
    }

    void Apply()
    {
        if (_enabled)
        {
            nrfx_gppi_conn_enable(_channel);
        }
        else
        {
            nrfx_gppi_conn_disable(_channel);
        }
    }
#else
    uint8_t _channel;

    ReturnCode Allocate(uint32_t, uint32_t)
    {
        return ErrorConverter::Convert(nrfx_gppi_channel_alloc(&_channel));
    }

    ReturnCode Attach(EventAddress event)
    {
        nrfx_gppi_event_endpoint_setup(_channel, event.GetAddress());
        return ReturnCode::Success;
    }

    ReturnCode Attach(TaskAddress task)
    {
        nrfx_gppi_task_endpoint_setup(_channel, task.GetAddress());
        return ReturnCode::Success;
    }

    void Apply()
    {
        if (_enabled)
        {
            nrfx_gppi_channels_enable(BIT(_channel));
        }
        else
        {
            nrfx_gppi_channels_disable(BIT(_channel));
        }
    }
#endif
};

}
