#pragma once

#include "IGpio.h"
#include "Array.h"
#include "ErrorConverter.h"
#include "EventHandler.h"
#include "Work.h"
#include "GpioDirection.h"
#include "CallbackContainer.h"
#include "GpioInterruptMode.h"
#include "TaskAddress.h"

#include <concepts>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>


class Gpio : public IGpio
{
public:
    Gpio(const gpio_dt_spec& spec, bool scheduled) : _spec(spec),
        _scheduled(scheduled), _container(this), _configured(false)
    {
    }

    Gpio(const gpio_dt_spec& spec) : Gpio(spec, false)
    {
    }

    // Scheduled on the given queue instead of the system work queue.
    Gpio(const gpio_dt_spec& spec, WorkQueueBase& queue) : _spec(spec),
        _scheduled(true), _container(this), _work(&queue), _configured(false)
    {
    }

    // The driver's list of callbacks points at this object.
    Gpio(const Gpio&) = delete;
    Gpio& operator=(const Gpio&) = delete;
    Gpio(Gpio&&) = delete;
    Gpio& operator=(Gpio&&) = delete;

    ReturnCode Configure(GpioDirection direction)
    {
        if(_configured)
        {
            return ReturnCode::InvalidState;
        }

        if (!gpio_is_ready_dt(&_spec))
        {
            return ReturnCode::InvalidArgument;
        }

        if(_scheduled)
        {
            auto rc = _work.Initialize();
            CHECK_RETURN_CODE(rc);

            rc = _work.Worker.Subscribe(OnWork, this);
            CHECK_RETURN_CODE(rc);
        }

        auto flags = Convert(direction);
        int err = gpio_pin_configure_dt(&_spec, flags);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _configured = true;

        return ReturnCode::Success;
    }

    ReturnCode ConfigureInterrupt(GpioInterruptMode mode = GpioInterruptMode::OnActive)
    {
        if(!_configured)
        {
            return ReturnCode::InvalidState;
        }

        int err = gpio_pin_interrupt_configure_dt(&_spec, (int) mode);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);
        
        gpio_init_callback(&_container.CallbackContext, OnInterrupt, BIT(_spec.pin));
        err = gpio_add_callback(_spec.port, &_container.CallbackContext);
        return ErrorConverter::Convert(err);
    }

    ReturnCode Set(bool value) override
    {
        if(!_configured)
        {
            auto rc = Configure(GpioDirection::OutInactive);
            CHECK_RETURN_CODE(rc);
        }

        auto err = gpio_pin_set_dt(&_spec, (int) value);
        return ErrorConverter::Convert(err);
    }

    // Leaves `set` as it was if the pin can't be read. The read of a pin on an I/O expander goes over a bus,
    // and can fail.
    ReturnCode IsSet(bool& set)
    {
        auto rc = ConfigureToRead();
        CHECK_RETURN_CODE(rc);

        // 1 or 0, or an error.
        auto value = gpio_pin_get_dt(&_spec);
        rc = ErrorConverter::Convert(value);
        CHECK_RETURN_CODE(rc);

        set = value != 0;

        return ReturnCode::Success;
    }

    // Whether each of several pins of one port is set, from a single read of the port, so that all of them
    // are as they were at the same moment. Read one at a time, a pin can change between one read and the
    // next. `set` takes them in the order the pins are given, and is left as it was if they can't be read. It
    // has to be as long as there are pins, or the call doesn't compile. InvalidArgument if the pins aren't
    // all on one port.
    //
    //     Array<bool, 2> set;
    //     auto rc = Gpio::AreSet(set, phaseA, phaseB);
    template<std::same_as<Gpio>... Others>
    static ReturnCode AreSet(FixedSpan<bool, 1 + sizeof...(Others)> set, Gpio& first, Others&... others)
    {
        auto port = first._spec.port;

        if(((others._spec.port != port) || ...))
        {
            return ReturnCode::InvalidArgument;
        }

        // Each in turn, as far as the first that can't be configured.
        auto rc = first.ConfigureToRead();
        ((rc = rc == ReturnCode::Success ? others.ConfigureToRead() : rc), ...);
        CHECK_RETURN_CODE(rc);

        gpio_port_value_t levels;
        auto err = gpio_port_get(port, &levels);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        const Array<bool, 1 + sizeof...(Others)> read = { first.IsSetIn(levels), others.IsSetIn(levels)... };

        return read.AsFixedSpan().CopyTo(set);
    }

    EventHandler<> Interrupt;

private:
    const struct gpio_dt_spec _spec;
    bool _scheduled;
    CallbackContainer<gpio_callback> _container;
    Work _work;
    bool _configured;
    
    // A pin that hasn't been configured becomes an input when it's first read.
    ReturnCode ConfigureToRead()
    {
        return _configured ? ReturnCode::Success : Configure(GpioDirection::In);
    }

    // Whether this pin is set in what a read of its port gave.
    constexpr bool IsSetIn(gpio_port_value_t levels) const
    {
        return (levels & BIT(_spec.pin)) != 0;
    }

    ReturnCode OnWork()
    {
        return Interrupt.Invoke();
    }

    ReturnCode OnInterrupt()
    {
        return _scheduled ? _work.Run() : Interrupt.Invoke();
    }

    static ReturnCode OnWork(void* context)
    {
        return (static_cast<Gpio*>(context))->OnWork();
    }
    
    static void OnInterrupt(const struct device *device, struct gpio_callback *cb, uint32_t pin)
    {
        // this is crappy but we don't have a choice b/c linux bros think they're super clever
        auto* container = CONTAINER_OF(cb, CallbackContainer<gpio_callback>, CallbackContext);
        auto* gpio = static_cast<Gpio*>(container->Context);

        // The driver takes no result.
        (void) gpio->OnInterrupt();
    }

    static gpio_flags_t Convert(GpioDirection direction)
    {
        switch(direction)
        {
            case GpioDirection::In: return GPIO_INPUT;
            case GpioDirection::Out: return GPIO_OUTPUT;
            case GpioDirection::OutLow: return GPIO_OUTPUT_LOW;
            case GpioDirection::OutHigh: return GPIO_OUTPUT_HIGH;
            case GpioDirection::OutInactive: return GPIO_OUTPUT_INACTIVE;
            case GpioDirection::OutActive: return GPIO_OUTPUT_ACTIVE;
            case GpioDirection::Disconnected: return GPIO_DISCONNECTED;
        }

        return GPIO_DISCONNECTED;
    }
};
