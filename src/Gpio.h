#pragma once

#include "GpioPin.h"
#include "EventHandler.h"
#include "Work.h"
#include "CallbackContainer.h"
#include "GpioInterruptMode.h"
#include "TaskAddress.h"


class Gpio : public GpioPin
{
public:
    Gpio(const gpio_dt_spec& spec, bool scheduled) : GpioPin(spec), _scheduled(scheduled), _container(this)
    {
    }

    Gpio(const gpio_dt_spec& spec) : Gpio(spec, false)
    {
    }

    Gpio(const gpio_dt_spec& spec, WorkQueueBase& queue) : GpioPin(spec), _scheduled(true), _container(this),
        _work(&queue)
    {
    }

    Gpio(const Gpio&) = delete;
    Gpio& operator=(const Gpio&) = delete;
    Gpio(Gpio&&) = delete;
    Gpio& operator=(Gpio&&) = delete;

    ReturnCode ConfigureInterrupt(GpioInterruptMode mode = GpioInterruptMode::OnActive)
    {
        if(!IsConfigured())
        {
            return ReturnCode::InvalidState;
        }

        if(_scheduled && !_work.Worker.HasSubscribers())
        {
            auto rc = _work.Initialize();
            CHECK_RETURN_CODE(rc);

            rc = _work.Worker.Subscribe<&Gpio::OnWork>(this);
            CHECK_RETURN_CODE(rc);
        }

        const auto& spec = GetSpec();
        int err = gpio_pin_interrupt_configure_dt(&spec, (int) mode);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        gpio_init_callback(&_container.CallbackContext, OnInterrupt, BIT(spec.pin));
        err = gpio_add_callback(spec.port, &_container.CallbackContext);
        return ErrorConverter::Convert(err);
    }

    EventHandler<> Interrupt;

private:
    bool _scheduled;
    CallbackContainer<gpio_callback> _container;
    Work _work;

    ReturnCode OnWork()
    {
        return Interrupt.Invoke();
    }

    ReturnCode OnInterrupt()
    {
        return _scheduled ? _work.Run() : Interrupt.Invoke();
    }

    static void OnInterrupt(const struct device *device, struct gpio_callback *cb, uint32_t pin)
    {
        // this is crappy but we don't have a choice b/c linux bros think they're super clever
        auto* container = CONTAINER_OF(cb, CallbackContainer<gpio_callback>, CallbackContext);
        auto* gpio = static_cast<Gpio*>(container->Context);

        // The driver takes no result.
        (void) gpio->OnInterrupt();
    }
};
