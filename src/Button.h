#pragma once

#include "ReturnCode.h"
#include "GpioInterrupt.h"
#include "Timer.h"
#include "Work.h"

namespace ZCore
{

// Its events come from the system work queue.
class Button
{
public:
    Button(const gpio_dt_spec& spec) : _gpio(spec, HandlerContext::SystemWorkQueue)
    {
        // Nobody else subscribes to these, so there's room.
        (void) _gpio.Interrupt.Subscribe<&Button::OnToggle>(this);
        (void) _debounceTimer.Expired.Subscribe<&Button::OnDebounceTimeout>(this);
        (void) _clickTimer.Expired.Subscribe<&Button::OnClickTimeout>(this);
        (void) _holdTimer.Expired.Subscribe<&Button::OnHoldTimeout>(this);
    }

    Button(const Button&) = delete;
    Button& operator=(const Button&) = delete;
    Button(Button&&) = delete;
    Button& operator=(Button&&) = delete;

    // What starts a timer goes before it does: the pin starts the debounce, and that starts the other two.
    ~Button()
    {
        auto rc = _gpio.DisableInterrupt();
        Debug::WriteIfError(rc);

        rc = _debounceTimer.StopSync();
        Debug::WriteIfError(rc);
    }

    ReturnCode Initialize()
    {
        if(_initialized)
        {
            return ReturnCode::Success;
        }

        auto rc = _gpio.Configure(GpioDirection::In);
        CHECK_RETURN_CODE(rc);

        // Not every port can interrupt on both edges, and without the second one a release has to be polled for.
        _pollsForRelease = _gpio.ConfigureInterrupt(GpioInterruptMode::Both) != ReturnCode::Success;

        if(_pollsForRelease)
        {
            rc = _gpio.ConfigureInterrupt();
            CHECK_RETURN_CODE(rc);
        }

        _initialized = true;

        return ReturnCode::Success;
    }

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

    GpioInterrupt _gpio;
    Timer _debounceTimer{HandlerContext::SystemWorkQueue};
    Timer _clickTimer{HandlerContext::SystemWorkQueue};
    Timer _holdTimer{HandlerContext::SystemWorkQueue};
    uint32_t _clickCount = 0;
    bool _initialized = false;

    // As of the last debounce.
    bool _isPressed = false;
    bool _pollsForRelease = false;


    // The timers drop what their handlers return, so the error is written out here.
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
        // A read that fails counts as a release, or the next press could be missed.
        bool pressed = false;
        (void) Read(pressed);

        if(pressed && _pollsForRelease)
        {
            auto rc = _debounceTimer.Start(DebounceTimeout);
            CHECK_RETURN_CODE(rc);
        }

        if(pressed == _isPressed)
        {
            return ReturnCode::Success;
        }

        _isPressed = pressed;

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

}
