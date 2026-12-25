#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_utils.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Button.h"
#include "Clock.h"
#include "Gpio.h"

namespace
{
    constexpr gpio_pin_t Pin = 3;

    // A port whose reads can fail, as those of an I/O expander do when its bus does. It interrupts on the
    // edges it was asked for.
    class Port
    {
    public:
        // What a read gives instead of the level, when that's not 0.
        int Error = 0;

        void Reset()
        {
            Error = 0;
            _level = false;
            _trigger = 0;
            sys_slist_init(&_callbacks);
        }

        int Read(gpio_port_value_t& value) const
        {
            if(Error != 0)
            {
                return Error;
            }

            value = _level ? BIT(Pin) : 0;
            return 0;
        }

        void SetTrigger(enum gpio_int_trig trigger)
        {
            _trigger = trigger;
        }

        int ManageCallback(struct gpio_callback* callback, bool set)
        {
            return gpio_manage_callback(&_callbacks, callback, set);
        }

        void Set(bool level);

    private:
        bool _level = false;
        uint32_t _trigger = 0;
        sys_slist_t _callbacks = {};
    };

    Port port;

    int Configure(const struct device*, gpio_pin_t, gpio_flags_t)
    {
        return 0;
    }

    int Read(const struct device*, gpio_port_value_t* value)
    {
        return port.Read(*value);
    }

    int ConfigureInterrupt(const struct device*, gpio_pin_t, enum gpio_int_mode, enum gpio_int_trig trigger)
    {
        port.SetTrigger(trigger);
        return 0;
    }

    int ManageCallback(const struct device*, struct gpio_callback* callback, bool set)
    {
        return port.ManageCallback(callback, set);
    }

    DEVICE_API(gpio, api) =
    {
        .pin_configure = Configure,
        .port_get_raw = Read,
        .pin_interrupt_configure = ConfigureInterrupt,
        .manage_callback = ManageCallback,
    };

    // Zephyr's GPIO functions expect these two at the start of every port's config and data.
    const struct gpio_driver_config config = { .port_pin_mask = BIT(Pin) };
    struct gpio_driver_data data;

    DEVICE_DEFINE(port, "port", nullptr, nullptr, &data, &config, POST_KERNEL, CONFIG_GPIO_INIT_PRIORITY, &api);

    const struct gpio_dt_spec spec = { .port = DEVICE_GET(port), .pin = Pin, .dt_flags = 0 };

    void Port::Set(bool level)
    {
        if(level == _level)
        {
            return;
        }

        _level = level;

        if((_trigger & (level ? GPIO_INT_TRIG_HIGH : GPIO_INT_TRIG_LOW)) != 0)
        {
            gpio_fire_callbacks(&_callbacks, DEVICE_GET(port), BIT(Pin));
        }
    }

    // How long Button takes to make up its mind, with some to spare.
    constexpr TimeSpan Debounce = TimeSpan::FromMilliseconds(50);
    constexpr TimeSpan Click = TimeSpan::FromMilliseconds(800);
    constexpr TimeSpan Hold = TimeSpan::FromMilliseconds(3100);

    struct Events
    {
        uint32_t Pressed = 0;
        uint32_t SingleClicked = 0;
        uint32_t DoubleClicked = 0;
        uint32_t Held = 0;

        ReturnCode OnPressed()
        {
            Pressed++;
            return ReturnCode::Success;
        }

        ReturnCode OnSingleClicked()
        {
            SingleClicked++;
            return ReturnCode::Success;
        }

        ReturnCode OnDoubleClicked()
        {
            DoubleClicked++;
            return ReturnCode::Success;
        }

        ReturnCode OnHeld()
        {
            Held++;
            return ReturnCode::Success;
        }

        void Follow(Button& button)
        {
            zassert_equal((button.Pressed.Subscribe<Events, &Events::OnPressed>(this)), ReturnCode::Success);
            zassert_equal((button.SingleClicked.Subscribe<Events, &Events::OnSingleClicked>(this)),
                ReturnCode::Success);
            zassert_equal((button.DoubleClicked.Subscribe<Events, &Events::OnDoubleClicked>(this)),
                ReturnCode::Success);
            zassert_equal((button.Held.Subscribe<Events, &Events::OnHeld>(this)), ReturnCode::Success);
            zassert_equal(button.Initialize(), ReturnCode::Success);
        }

        uint32_t GetCount() const
        {
            return Pressed + SingleClicked + DoubleClicked + Held;
        }
    };

    void Reset(void*)
    {
        port.Reset();
    }
}

ZTEST_SUITE(gpio, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(gpio, test_a_read_gives_the_pins_level)
{
    Gpio gpio(spec);
    bool isSet = true;

    zassert_equal(gpio.IsSet(isSet), ReturnCode::Success);
    zassert_false(isSet);

    port.Set(true);
    zassert_equal(gpio.IsSet(isSet), ReturnCode::Success);
    zassert_true(isSet);
}

ZTEST(gpio, test_a_read_that_fails_is_an_error_and_leaves_the_value)
{
    Gpio gpio(spec);
    bool isSet = false;

    port.Error = -EIO;
    zassert_not_equal(gpio.IsSet(isSet), ReturnCode::Success, "a read that failed counted as one that worked");
    zassert_false(isSet, "a read that failed counted as set");

    isSet = true;
    zassert_not_equal(gpio.IsSet(isSet), ReturnCode::Success);
    zassert_true(isSet, "a read that failed counted as clear");
}

ZTEST_SUITE(button, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(button, test_a_click_is_a_press_and_then_a_click)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 1);

    port.Set(false);
    Clock::Sleep(Hold);
    zassert_equal(events.SingleClicked, 1);
    zassert_equal(events.GetCount(), 2);
}

ZTEST(button, test_a_hold_is_a_press_and_then_a_hold)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(true);
    Clock::Sleep(Hold);
    zassert_equal(events.Pressed, 1);
    zassert_equal(events.Held, 1);
    zassert_equal(events.GetCount(), 2);
}

ZTEST(button, test_nothing_is_reported_while_reads_fail)
{
    Button button(spec);
    Events events;
    bool isPressed = false;

    events.Follow(button);

    port.Error = -EIO;
    zassert_not_equal(button.IsPressed(isPressed), ReturnCode::Success);
    zassert_false(isPressed);

    port.Set(true);
    Clock::Sleep(Hold);
    zassert_equal(events.Pressed, 0, "a read that failed counted as a press");
    zassert_equal(events.Held, 0, "a read that failed counted as a hold");
    zassert_equal(events.GetCount(), 0);
}

ZTEST(button, test_a_read_that_fails_after_a_press_is_not_a_hold)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 1);

    port.Set(false);
    port.Error = -EIO;
    Clock::Sleep(Hold);
    zassert_equal(events.Held, 0, "a read that failed counted as a hold");
    zassert_equal(events.GetCount(), 1);
}

ZTEST(button, test_a_button_works_again_once_reads_do)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Error = -EIO;
    port.Set(true);
    Clock::Sleep(Debounce);
    port.Set(false);
    Clock::Sleep(Hold);
    zassert_equal(events.GetCount(), 0);

    port.Error = 0;
    port.Set(true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 1);

    port.Set(false);
    Clock::Sleep(Hold);
    zassert_equal(events.SingleClicked, 1);
    zassert_equal(events.GetCount(), 2);
}
