#pragma once

#include "Gpio.h"
#include "EventHandler.h"
#include "Work.h"
#include "CallbackContainer.h"
#include "GpioInterruptMode.h"
#include "HandlerContext.h"
#include "TaskAddress.h"


class GpioInterrupt : public Gpio
{
public:
    [[deprecated("Pass a HandlerContext. Without one, handlers run in an interrupt now, but later on a work queue.")]]
    GpioInterrupt(const gpio_dt_spec& spec) : GpioInterrupt(spec, HandlerContext::Interrupt)
    {
    }

    GpioInterrupt(const gpio_dt_spec& spec, HandlerContext context) : Gpio(spec),
        _scheduled(context == HandlerContext::SystemWorkQueue), _container(this)
    {
    }

    // The older way to pass a HandlerContext.
    GpioInterrupt(const gpio_dt_spec& spec, bool scheduled) : GpioInterrupt(spec, scheduled ?
        HandlerContext::SystemWorkQueue : HandlerContext::Interrupt)
    {
    }

    GpioInterrupt(const gpio_dt_spec& spec, WorkQueueBase& queue) : Gpio(spec), _scheduled(true), _container(this),
        _work(&queue)
    {
    }

    // Waits for a handler that's running on a work queue, so a handler can't destroy its own interrupt.
    ~GpioInterrupt()
    {
        auto rc = DisableInterrupt();
        Debug::WriteIfError(rc);
    }

    ReturnCode ConfigureInterrupt(GpioInterruptMode mode = GpioInterruptMode::OnActive)
    {
        if(!IsConfigured())
        {
            return ReturnCode::InvalidState;
        }

        if(_scheduled && !_work.Worker.HasSubscribers())
        {
            auto rc = _work.Worker.Subscribe<&GpioInterrupt::OnWork>(this);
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

    // Turns the pin's interrupt off, for any other GpioInterrupt on the pin too, and waits for a handler that's running
    // on a work queue. Not from that handler or an interrupt.
    ReturnCode DisableInterrupt()
    {
        if(_container.CallbackContext.handler == nullptr)
        {
            return ReturnCode::Success;
        }

        // Before the pin's interrupt, as turning that off can fail on an I/O expander.
        const auto& spec = GetSpec();
        auto err = gpio_remove_callback(spec.port, &_container.CallbackContext);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _container.CallbackContext.handler = nullptr;

        rc = _work.CancelSync();
        CHECK_RETURN_CODE(rc);

        err = gpio_pin_interrupt_configure_dt(&spec, GPIO_INT_DISABLE);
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
        auto* gpio = static_cast<GpioInterrupt*>(container->Context);

        // The driver takes no result.
        (void) gpio->OnInterrupt();
    }
};
