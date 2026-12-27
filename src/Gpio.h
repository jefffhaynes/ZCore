#pragma once

#include "IGpio.h"
#include "Array.h"
#include "ErrorConverter.h"
#include "GpioDirection.h"

#include <concepts>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>

namespace ZCore
{

// GpioInterrupt adds interrupts, for far more RAM.
class Gpio : public IGpio
{
public:
    constexpr Gpio(const gpio_dt_spec& spec) : _spec(spec)
    {
    }

    Gpio(const Gpio&) = delete;
    Gpio& operator=(const Gpio&) = delete;
    Gpio(Gpio&&) = delete;
    Gpio& operator=(Gpio&&) = delete;

    // Only once: InvalidState for another direction than the first.
    ReturnCode Configure(GpioDirection direction)
    {
        if(_configured)
        {
            return direction == _direction ? ReturnCode::Success : ReturnCode::InvalidState;
        }

        if (!gpio_is_ready_dt(&_spec))
        {
            return ReturnCode::InvalidState;
        }

        auto flags = Convert(direction);
        int err = gpio_pin_configure_dt(&_spec, flags);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _configured = true;
        _direction = direction;
        _isOutput = (flags & GPIO_OUTPUT) != 0;
        _isReadable = !_isOutput;

        return ReturnCode::Success;
    }

    // InvalidState on an input, which is what reading a pin that isn't configured makes it.
    ReturnCode Set(bool value) override
    {
        if(!_configured)
        {
            auto rc = Configure(GpioDirection::OutInactive);
            CHECK_RETURN_CODE(rc);
        }

        if(!_isOutput)
        {
            return ReturnCode::InvalidState;
        }

        auto err = gpio_pin_set_dt(&_spec, (int) value);
        return ErrorConverter::Convert(err);
    }

    // An output reads as its pin's level, which something else can hold on an open-drain one.
    ReturnCode IsSet(bool& set)
    {
        auto rc = ConfigureToRead();
        CHECK_RETURN_CODE(rc);

        auto value = gpio_pin_get_dt(&_spec);
        rc = ErrorConverter::Convert(value);
        CHECK_RETURN_CODE(rc);

        set = value != 0;

        return ReturnCode::Success;
    }

    // From a single read of the port, so that all the pins are as they were at the same moment. InvalidArgument if they
    // aren't all on one port.
    template<std::derived_from<Gpio>... Others>
    static ReturnCode AreSet(FixedSpan<bool, 1 + sizeof...(Others)> set, Gpio& first, Others&... others)
    {
        auto port = first._spec.port;

        if(((others._spec.port != port) || ...))
        {
            return ReturnCode::InvalidArgument;
        }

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

protected:
    constexpr const gpio_dt_spec& GetSpec() const
    {
        return _spec;
    }

    constexpr bool IsConfigured() const
    {
        return _configured;
    }

private:
    const gpio_dt_spec _spec;
    bool _configured = false;
    GpioDirection _direction = GpioDirection::Disconnected;
    bool _isOutput = false;
    bool _isReadable = false;

    ReturnCode ConfigureToRead()
    {
        if(!_configured)
        {
            return Configure(GpioDirection::In);
        }

        if(_isReadable)
        {
            return ReturnCode::Success;
        }

        // An output's input buffer can be off, as on nRF, and it would read low. This leaves its level alone.
        auto err = gpio_pin_configure_dt(&_spec, GPIO_OUTPUT | GPIO_INPUT);

        // Drivers with nothing to turn on tend to refuse the two together.
        if(err != -ENOTSUP)
        {
            auto rc = ErrorConverter::Convert(err);
            CHECK_RETURN_CODE(rc);
        }

        _isReadable = true;

        return ReturnCode::Success;
    }

    constexpr bool IsSetIn(gpio_port_value_t levels) const
    {
        return (levels & BIT(_spec.pin)) != 0;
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

}
