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
    // The pin that the tests of a single pin use.
    constexpr gpio_pin_t Pin = 3;

    // A port whose reads can fail, as those of an I/O expander do when its bus does. It interrupts on the
    // edges it was asked for.
    class Port
    {
    public:
        // What a read gives instead of the levels, when that's not 0.
        int Error = 0;

        // The pins that change level after every read, as a signal that keeps moving does between one read
        // and the next.
        gpio_port_pins_t Moving = 0;

        uint32_t Reads = 0;

        void Reset()
        {
            Error = 0;
            Moving = 0;
            Reads = 0;
            _levels = 0;
            _inputs = 0;
            _trigger = 0;
            sys_slist_init(&_callbacks);
        }

        int Read(gpio_port_value_t& levels)
        {
            if(Error != 0)
            {
                return Error;
            }

            Reads++;
            levels = _levels;
            _levels ^= Moving;

            return 0;
        }

        void Configure(gpio_pin_t pin, gpio_flags_t flags)
        {
            WRITE_BIT(_inputs, pin, (flags & GPIO_INPUT) != 0);
        }

        bool IsInput(gpio_pin_t pin) const
        {
            return (_inputs & BIT(pin)) != 0;
        }

        void SetTrigger(enum gpio_int_trig trigger)
        {
            _trigger = trigger;
        }

        int ManageCallback(const struct device* device, struct gpio_callback* callback, bool set)
        {
            _device = device;
            return gpio_manage_callback(&_callbacks, callback, set);
        }

        // Changes a pin's level, and interrupts if that's an edge the port was asked for.
        void Set(gpio_pin_t pin, bool level)
        {
            if(level == ((_levels & BIT(pin)) != 0))
            {
                return;
            }

            WRITE_BIT(_levels, pin, level);

            if((_trigger & (level ? GPIO_INT_TRIG_HIGH : GPIO_INT_TRIG_LOW)) != 0)
            {
                gpio_fire_callbacks(&_callbacks, _device, BIT(pin));
            }
        }

    private:
        gpio_port_value_t _levels = 0;
        gpio_port_pins_t _inputs = 0;
        uint32_t _trigger = 0;
        sys_slist_t _callbacks = {};

        // Known once a callback has been added, which is before there's one to call.
        const struct device* _device = nullptr;
    };

    // Zephyr's GPIO functions expect a gpio_driver_config at the start of every port's config, and a
    // gpio_driver_data at the start of its data.
    struct Config
    {
        struct gpio_driver_config Common;
        Port* Instance;
    };

    Port& GetPort(const struct device* device)
    {
        return *static_cast<const Config*>(device->config)->Instance;
    }

    int Configure(const struct device* device, gpio_pin_t pin, gpio_flags_t flags)
    {
        GetPort(device).Configure(pin, flags);
        return 0;
    }

    int Read(const struct device* device, gpio_port_value_t* levels)
    {
        return GetPort(device).Read(*levels);
    }

    int ConfigureInterrupt(const struct device* device, gpio_pin_t, enum gpio_int_mode, enum gpio_int_trig trigger)
    {
        GetPort(device).SetTrigger(trigger);
        return 0;
    }

    int ManageCallback(const struct device* device, struct gpio_callback* callback, bool set)
    {
        return GetPort(device).ManageCallback(device, callback, set);
    }

    DEVICE_API(gpio, api) =
    {
        .pin_configure = Configure,
        .port_get_raw = Read,
        .pin_interrupt_configure = ConfigureInterrupt,
        .manage_callback = ManageCallback,
    };

    Port port;
    Port otherPort;

    const Config config = { .Common = { .port_pin_mask = UINT32_MAX }, .Instance = &port };
    const Config otherConfig = { .Common = { .port_pin_mask = UINT32_MAX }, .Instance = &otherPort };

    struct gpio_driver_data data;
    struct gpio_driver_data otherData;

    DEVICE_DEFINE(port, "port", nullptr, nullptr, &data, &config, POST_KERNEL, CONFIG_GPIO_INIT_PRIORITY, &api);
    DEVICE_DEFINE(other_port, "other_port", nullptr, nullptr, &otherData, &otherConfig, POST_KERNEL,
        CONFIG_GPIO_INIT_PRIORITY, &api);

    const struct gpio_dt_spec spec = { .port = DEVICE_GET(port), .pin = Pin, .dt_flags = 0 };

    struct gpio_dt_spec OnPort(gpio_pin_t pin, gpio_dt_flags_t flags = 0)
    {
        return { .port = DEVICE_GET(port), .pin = pin, .dt_flags = flags };
    }

    struct gpio_dt_spec OnOtherPort(gpio_pin_t pin)
    {
        return { .port = DEVICE_GET(other_port), .pin = pin, .dt_flags = 0 };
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
        otherPort.Reset();

        // Which pins are active low, which Zephyr keeps from a pin's last configuration.
        data.invert = 0;
        otherData.invert = 0;
    }
}

ZTEST_SUITE(gpio, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(gpio, test_a_read_gives_the_pins_level)
{
    Gpio gpio(spec);
    bool isSet = true;

    zassert_equal(gpio.IsSet(isSet), ReturnCode::Success);
    zassert_false(isSet);

    port.Set(Pin, true);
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

ZTEST(gpio, test_pins_read_together_give_each_pins_level)
{
    Gpio first(OnPort(1));
    Gpio second(OnPort(4));
    Gpio third(OnPort(30));
    Array<bool, 3> set;

    port.Set(1, true);
    port.Set(30, true);
    zassert_equal(Gpio::AreSet(set, first, second, third), ReturnCode::Success);
    zassert_true(set.Get<0>());
    zassert_false(set.Get<1>());
    zassert_true(set.Get<2>());

    // In the order the pins are given, whatever order they have on the port.
    Array<bool, 2> swapped;
    zassert_equal(Gpio::AreSet(swapped, second, first), ReturnCode::Success);
    zassert_false(swapped.Get<0>());
    zassert_true(swapped.Get<1>());

    Array<bool, 1> alone;
    zassert_equal(Gpio::AreSet(alone, third), ReturnCode::Success);
    zassert_true(alone.Get<0>());
}

ZTEST(gpio, test_pins_read_together_can_fill_part_of_something_longer)
{
    Gpio first(OnPort(1));
    Gpio second(OnPort(4));
    Array<bool, 3> set = { false, true, true };

    port.Set(1, true);
    zassert_equal(Gpio::AreSet(set.AsFixedSpan().Take<2>(), first, second), ReturnCode::Success);
    zassert_true(set.Get<0>());
    zassert_false(set.Get<1>());
    zassert_true(set.Get<2>(), "wrote past the pins it read");
}

ZTEST(gpio, test_pins_read_together_are_from_one_read)
{
    Gpio first(OnPort(1));
    Gpio second(OnPort(4));
    Array<bool, 2> set;
    bool isFirstSet = false;
    bool isSecondSet = false;

    // Two pins that are always at the same level as each other, and that one read after the other doesn't
    // find so.
    port.Moving = BIT(1) | BIT(4);
    zassert_equal(first.IsSet(isFirstSet), ReturnCode::Success);
    zassert_equal(second.IsSet(isSecondSet), ReturnCode::Success);
    zassert_not_equal(isFirstSet, isSecondSet, "the pins stood still");

    port.Reads = 0;
    zassert_equal(Gpio::AreSet(set, first, second), ReturnCode::Success);
    zassert_equal(port.Reads, 1);
    zassert_equal(set.Get<0>(), set.Get<1>(), "read at different moments");
}

ZTEST(gpio, test_pins_read_together_can_be_active_low)
{
    Gpio activeHigh(OnPort(1));
    Gpio activeLow(OnPort(4, GPIO_ACTIVE_LOW));
    Array<bool, 2> set;

    zassert_equal(Gpio::AreSet(set, activeHigh, activeLow), ReturnCode::Success);
    zassert_false(set.Get<0>());
    zassert_true(set.Get<1>(), "a pin that's active low and low isn't set");

    port.Set(1, true);
    port.Set(4, true);
    zassert_equal(Gpio::AreSet(set, activeHigh, activeLow), ReturnCode::Success);
    zassert_true(set.Get<0>());
    zassert_false(set.Get<1>(), "a pin that's active low and high is set");
}

ZTEST(gpio, test_pins_read_together_become_inputs_unless_configured)
{
    Gpio first(OnPort(1));
    Gpio second(OnPort(4));
    Gpio output(OnPort(7));
    Array<bool, 3> set;

    zassert_equal(output.Configure(GpioDirection::Out), ReturnCode::Success);
    zassert_equal(Gpio::AreSet(set, first, second, output), ReturnCode::Success);

    zassert_true(port.IsInput(1));
    zassert_true(port.IsInput(4));
    zassert_false(port.IsInput(7), "configured a pin again");
}

ZTEST(gpio, test_pins_of_two_ports_are_not_read_together)
{
    Gpio here(OnPort(1));
    Gpio there(OnOtherPort(4));
    Array<bool, 2> set = { true, false };

    zassert_equal(Gpio::AreSet(set, here, there), ReturnCode::InvalidArgument);
    zassert_equal(Gpio::AreSet(set, there, here), ReturnCode::InvalidArgument);

    zassert_equal(port.Reads + otherPort.Reads, 0);
    zassert_false(port.IsInput(1), "configured a pin it then didn't read");
    zassert_true(set.Get<0>());
    zassert_false(set.Get<1>());
}

ZTEST(gpio, test_a_read_together_that_fails_is_an_error_and_leaves_the_values)
{
    Gpio first(OnPort(1));
    Gpio second(OnPort(4));
    Array<bool, 2> set = { true, false };

    port.Error = -EIO;
    zassert_equal(Gpio::AreSet(set, first, second), ReturnCode::IoError);
    zassert_true(set.Get<0>(), "a read that failed counted as clear");
    zassert_false(set.Get<1>(), "a read that failed counted as set");
}

ZTEST_SUITE(button, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(button, test_a_click_is_a_press_and_then_a_click)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 1);

    port.Set(Pin, false);
    Clock::Sleep(Hold);
    zassert_equal(events.SingleClicked, 1);
    zassert_equal(events.GetCount(), 2);
}

ZTEST(button, test_a_hold_is_a_press_and_then_a_hold)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(Pin, true);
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

    port.Set(Pin, true);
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

    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 1);

    port.Set(Pin, false);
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
    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    port.Set(Pin, false);
    Clock::Sleep(Hold);
    zassert_equal(events.GetCount(), 0);

    port.Error = 0;
    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 1);

    port.Set(Pin, false);
    Clock::Sleep(Hold);
    zassert_equal(events.SingleClicked, 1);
    zassert_equal(events.GetCount(), 2);
}
