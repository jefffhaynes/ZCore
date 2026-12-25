#pragma once

#include "ReturnCode.h"
#include "Gpio.h"
#include "Timer.h"
#include "Work.h"


class Button
{
public:
    Button(const gpio_dt_spec& spec) : _gpio(spec, true)
    {
        // Nobody else subscribes to these, so there's room.
        (void) _gpio.Interrupt.Subscribe<Button, &Button::OnToggle>(this);
        (void) _debounceTimer.Expired.Subscribe<Button, &Button::OnDebounceTimeout>(this);
        (void) _clickTimer.Expired.Subscribe<Button, &Button::OnClickTimeout>(this);
        (void) _holdTimer.Expired.Subscribe<Button, &Button::OnHoldTimeout>(this);
    }

    // Its pin and timers call back into this object.
    Button(const Button&) = delete;
    Button& operator=(const Button&) = delete;
    Button(Button&&) = delete;
    Button& operator=(Button&&) = delete;

    ReturnCode Initialize()
    {
        auto rc = _gpio.Configure(GpioDirection::In);
        CHECK_RETURN_CODE(rc);

        return _gpio.ConfigureInterrupt();
    }

    // Leaves `pressed` as it was if the pin can't be read.
    ReturnCode IsPressed(bool& pressed)
    {
        return _gpio.IsSet(pressed);
    }

    EventHandler<> Pressed;
    EventHandler<> SingleClicked;
    EventHandler<> DoubleClicked;
    EventHandler<> Held;

private:
    static constexpr TimeSpan DebounceTimeout = TimeSpan::FromMilliseconds(20);
    static constexpr TimeSpan ClickTimeout = TimeSpan::FromMilliseconds(750);
    static constexpr TimeSpan HoldTimeout = TimeSpan::FromMilliseconds(3000);

    Gpio _gpio;
    Timer _debounceTimer;
    Timer _clickTimer;
    Timer _holdTimer;
    uint32_t _clickCount = 0;


    // What the timer handlers read the pin with. If it can't be read the button may be down or up, so they
    // raise nothing. Their timers drop what they return, so the error is written out here.
    ReturnCode Read(bool& pressed)
    {
        auto rc = IsPressed(pressed);
        Debug::WriteIfError(rc);

        return rc;
    }

    ReturnCode OnPressed()
    {
        if (!_clickTimer.IsRunning())
        {
            _clickCount = 0;
        }

        auto rc = _clickTimer.Start(ClickTimeout);
        CHECK_RETURN_CODE(rc);

        rc = _holdTimer.Start(HoldTimeout);
        CHECK_RETURN_CODE(rc);

        _clickCount++;

        return Pressed.Invoke();
    }

    ReturnCode OnReleased()
    {
        return _holdTimer.Stop();
    }

    ReturnCode OnToggle()
    {
        if (_debounceTimer.IsRunning())
        {
            return ReturnCode::Success;
        }

        return _debounceTimer.Start(DebounceTimeout);
    }

    ReturnCode OnDebounceTimeout()
    {
        bool pressed;
        auto rc = Read(pressed);
        CHECK_RETURN_CODE(rc);

        return pressed ? OnPressed() : OnReleased();
    }

    ReturnCode OnClickTimeout()
    {
        bool pressed;
        auto rc = Read(pressed);
        CHECK_RETURN_CODE(rc);

        if (pressed)
        {
            return ReturnCode::Success;
        }

        switch (_clickCount)
        {
            case 1:
                rc = SingleClicked.Invoke(); break;
            case 2:
                rc = DoubleClicked.Invoke(); break;
            default:
                rc = ReturnCode::Success;
        }

        _clickCount = 0;

        return rc;
    }

    ReturnCode OnHoldTimeout()
    {
        bool pressed;
        auto rc = Read(pressed);
        CHECK_RETURN_CODE(rc);

        if (!pressed)
        {
            return ReturnCode::Success;
        }

        return Held.Invoke();
    }
};