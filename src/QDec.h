#pragma once

#include "Device.h"
#include "QDecOptions.h"
#include "ErrorConverter.h"
#include "EventHandler.h"
#include "Flags.h"
#include "HandlerContext.h"
#include <Units/Angle.h>
#include <Work.h>

#include <Debug.h>

// The rotation channel is a delta on nRF but an absolute angle on STM32.
#if defined(CONFIG_QDEC_NRFX)
#include <hal/nrf_qdec.h>
#elif defined(CONFIG_QDEC_STM32)
#include "Timer.h"
#else
#error "QDec.h needs a quadrature decoder driver it supports (nRF QDEC or STM32 timer encoder)"
#endif

namespace ZCore
{

class QDec : public Device
{
public:
    [[deprecated("Pass a HandlerContext. Without one, handlers run in an interrupt now, but later on a work queue.")]]
    QDec(const struct device* device) : QDec(device, HandlerContext::Interrupt)
    {
    }

    // The older way to pass a HandlerContext.
    QDec(const struct device* device, QDecOptions options) : QDec(device,
        Flags::HasFlag(options, QDecOptions::Scheduled) ? HandlerContext::SystemWorkQueue : HandlerContext::Interrupt)
    {
    }

    QDec(const struct device* device, HandlerContext context) : Device(device),
        _isScheduled(context == HandlerContext::SystemWorkQueue)
#if defined(CONFIG_QDEC_NRFX)
        , Trigger(SENSOR_TRIG_DATA_READY, SENSOR_CHAN_ROTATION, this)
#endif
    {
        // Nobody else subscribes to these, so there's room.
        (void) _work.Worker.Subscribe<&QDec::OnWork>(this);
#if defined(CONFIG_QDEC_STM32)
        (void) _pollTimer.Expired.Subscribe<&QDec::OnPoll>(this);
#endif
    }

#if defined(CONFIG_QDEC_NRFX)
    ~QDec()
    {
        auto err = sensor_trigger_set(GetDevice(), &Trigger, nullptr);
        Debug::WriteIfError(ErrorConverter::Convert(err));
    }
#endif

    EventHandler<Angle> ValueUpdated;

    ReturnCode Initialize()
    {
        if(_initialized)
        {
            return ReturnCode::Success;
        }

        auto rc = FailIfNotReady();
        CHECK_RETURN_CODE(rc);

#if defined(CONFIG_QDEC_NRFX)
        // Zephyr's driver leaves the debounce filter off.
        auto* registers = GetRegisters(GetDevice());
        if (registers != nullptr)
        {
            nrf_qdec_dbfen_enable(registers);
        }

        auto err = sensor_trigger_set(GetDevice(), &Trigger, OnDataReady);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);
#else
        rc = Read(_position);
        CHECK_RETURN_CODE(rc);

        rc = _pollTimer.Start(PollInterval, TimerMode::Repeating);
        CHECK_RETURN_CODE(rc);
#endif

        _initialized = true;

        return ReturnCode::Success;
    }

    Angle GetValue() const
    {
        return _value;
    }

private:
    bool _isScheduled;
    bool _initialized = false;
    Angle _value;
    Work _work;

    ReturnCode Read(Angle& angle)
    {
        // The driver only gives what its last fetch took, even when it has just signalled new data.
        auto err = sensor_sample_fetch(GetDevice());

        // An overflow says the decoder missed some steps. The fetch has still taken the ones it counted.
        auto rc = err == -EOVERFLOW ? ReturnCode::Success : ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        struct sensor_value raw;
        err = sensor_channel_get(GetDevice(), SENSOR_CHAN_ROTATION, &raw);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        auto degrees = raw.val1 + raw.val2 / 1000000.0f;
        angle = Angle::FromDegrees(degrees);

        return ReturnCode::Success;
    }

    ReturnCode Accumulate(Angle rotation)
    {
        _value += rotation;

        return _isScheduled ? _work.Run() : OnWork();
    }

    ReturnCode OnWork()
    {
        return ValueUpdated.Invoke(_value);
    }

#if defined(CONFIG_QDEC_NRFX)
    struct SensorTriggerWithContext : public sensor_trigger
    {
        SensorTriggerWithContext(sensor_trigger_type t, sensor_channel c, void* ctx = nullptr)
            : sensor_trigger{t, c}, Context(ctx) {}

        void* Context;
    };

    const struct SensorTriggerWithContext Trigger;

    ReturnCode OnDataReady()
    {
        Angle value;
        auto rc = Read(value);
        CHECK_RETURN_CODE(rc);

        return Accumulate(value);
    }

    static void OnDataReady(const struct device *dev, const struct sensor_trigger *trigger)
    {
        auto triggerWithContext = static_cast<const SensorTriggerWithContext*>(trigger);
        auto instance = static_cast<QDec*>(triggerWithContext->Context);

        // The driver takes no result.
        (void) instance->OnDataReady();
    }

    // From devicetree: the driver's config layout changes between SDK releases.
    static NRF_QDEC_Type* GetRegisters(const struct device* device)
    {
#define ZCORE_QDEC_REGISTERS(node)                                          \
        if (device == DEVICE_DT_GET(node))                                  \
        {                                                                   \
            return reinterpret_cast<NRF_QDEC_Type*>(DT_REG_ADDR(node));     \
        }

        DT_FOREACH_STATUS_OKAY(nordic_nrf_qdec, ZCORE_QDEC_REGISTERS)

#undef ZCORE_QDEC_REGISTERS

        return nullptr;
    }
#else
    // The shaft must turn less than half a revolution between reads.
    static constexpr TimeSpan PollInterval = TimeSpan::FromMilliseconds(10);

    Timer _pollTimer{HandlerContext::Interrupt};
    Angle _position;

    ReturnCode OnPoll()
    {
        Angle position;
        auto rc = Read(position);
        CHECK_RETURN_CODE(rc);

        auto degrees = (position - _position).ToDegrees();

        if (degrees > 180)
        {
            degrees -= 360;
        }
        else if (degrees < -180)
        {
            degrees += 360;
        }

        _position = position;

        return degrees == 0 ? ReturnCode::Success : Accumulate(Angle::FromDegrees(degrees));
    }
#endif
};

}
