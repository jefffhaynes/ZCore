#include <optional>
#include <type_traits>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_utils.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Button.h"
#include "Clock.h"
#include "Gpio.h"
#include "GpioInterrupt.h"
#include "WorkQueue.h"

using namespace ZCore;

namespace
{
    constexpr gpio_pin_t Pin = 3;

    // An app can have many of these, so anything that makes them bigger should be deliberate.
    static_assert(sizeof(Gpio) <= 4 * sizeof(void*));

    static_assert(std::has_virtual_destructor_v<IGpio>);

    // Its reads can fail, as those of an I/O expander do when its bus does.
    class Port
    {
    public:
        int Error = 0;

        // The pins that change level after every read, as a moving signal does between one read and the next.
        gpio_port_pins_t Moving = 0;

        uint32_t Reads = 0;

        // Whether it can interrupt on both edges, which not every port can.
        bool HasBothEdges = true;

        // Whether an output's input buffer is off until it's configured as an input too, as on nRF.
        bool HasInputBuffers = true;

        // What it gives for a pin that's an output and an input.
        int BothWaysError = 0;

        void Reset()
        {
            Error = 0;
            HasBothEdges = true;
            HasInputBuffers = true;
            BothWaysError = 0;
            Moving = 0;
            Reads = 0;
            _levels = 0;
            _inputs = 0;
            _outputs = 0;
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
            levels = HasInputBuffers ? _levels & (_inputs | ~_outputs) : _levels;
            _levels ^= Moving;

            return 0;
        }

        int Configure(gpio_pin_t pin, gpio_flags_t flags)
        {
            if((flags & GPIO_INPUT) != 0 && (flags & GPIO_OUTPUT) != 0 && BothWaysError != 0)
            {
                return BothWaysError;
            }

            WRITE_BIT(_inputs, pin, (flags & GPIO_INPUT) != 0);
            WRITE_BIT(_outputs, pin, (flags & GPIO_OUTPUT) != 0);

            if((flags & (GPIO_OUTPUT_INIT_LOW | GPIO_OUTPUT_INIT_HIGH)) != 0)
            {
                WRITE_BIT(_levels, pin, (flags & GPIO_OUTPUT_INIT_HIGH) != 0);
            }

            return 0;
        }

        void Write(gpio_port_pins_t pins, bool level)
        {
            _levels = level ? _levels | pins : _levels & ~pins;
        }

        bool IsHigh(gpio_pin_t pin) const
        {
            return (_levels & BIT(pin)) != 0;
        }

        bool IsOutput(gpio_pin_t pin) const
        {
            return (_outputs & BIT(pin)) != 0;
        }

        bool IsInput(gpio_pin_t pin) const
        {
            return (_inputs & BIT(pin)) != 0;
        }

        int SetTrigger(enum gpio_int_trig trigger)
        {
            if(trigger == GPIO_INT_TRIG_BOTH && !HasBothEdges)
            {
                return -ENOTSUP;
            }

            _trigger = trigger;

            return Error;
        }

        bool IsInterruptOn() const
        {
            return _trigger != 0;
        }

        bool HasCallback() const
        {
            return !sys_slist_is_empty(&_callbacks);
        }

        int ManageCallback(const struct device* device, struct gpio_callback* callback, bool set)
        {
            _device = device;
            return gpio_manage_callback(&_callbacks, callback, set);
        }

        void Set(gpio_pin_t pin, bool level)
        {
            if(level == IsHigh(pin))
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
        gpio_port_pins_t _outputs = 0;
        uint32_t _trigger = 0;
        sys_slist_t _callbacks = {};

        // Known once a callback has been added, which is before there's one to call.
        const struct device* _device = nullptr;
    };

    // Zephyr expects every port's config and data to start with a gpio_driver_config and a gpio_driver_data.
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
        return GetPort(device).Configure(pin, flags);
    }

    int Read(const struct device* device, gpio_port_value_t* levels)
    {
        return GetPort(device).Read(*levels);
    }

    int WriteHigh(const struct device* device, gpio_port_pins_t pins)
    {
        GetPort(device).Write(pins, true);
        return 0;
    }

    int WriteLow(const struct device* device, gpio_port_pins_t pins)
    {
        GetPort(device).Write(pins, false);
        return 0;
    }

    int ConfigureInterrupt(const struct device* device, gpio_pin_t, enum gpio_int_mode, enum gpio_int_trig trigger)
    {
        return GetPort(device).SetTrigger(trigger);
    }

    int ManageCallback(const struct device* device, struct gpio_callback* callback, bool set)
    {
        return GetPort(device).ManageCallback(device, callback, set);
    }

    DEVICE_API(gpio, api) =
    {
        .pin_configure = Configure,
        .port_get_raw = Read,
        .port_set_bits_raw = WriteHigh,
        .port_clear_bits_raw = WriteLow,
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

    struct Listener
    {
        uint32_t Count = 0;
        k_tid_t Thread = nullptr;

        ReturnCode OnInterrupt()
        {
            Count++;
            Thread = k_current_get();
            return ReturnCode::Success;
        }
    };

    WorkQueue<2048> queue;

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

    // Always at the same level as each other, which one read after the other wouldn't find.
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
    zassert_true(port.IsOutput(7), "an output became an input");
}

ZTEST(gpio, test_an_output_can_be_read_back)
{
    for(int error : { 0, -ENOTSUP })
    {
        Gpio pin(OnPort(1));
        Gpio other(OnPort(4));

        // A port that refuses an output that's an input too has no input buffers to turn on.
        port.BothWaysError = error;
        port.HasInputBuffers = error == 0;

        for(bool level : { true, false, true })
        {
            bool isSet = !level;
            Array<bool, 2> set = { !level, level };

            zassert_equal(pin.Set(level), ReturnCode::Success);
            zassert_equal(other.Set(!level), ReturnCode::Success);

            zassert_equal(pin.IsSet(isSet), ReturnCode::Success);
            zassert_equal(isSet, level);

            zassert_equal(Gpio::AreSet(set, pin, other), ReturnCode::Success);
            zassert_equal(set.Get<0>(), level);
            zassert_equal(set.Get<1>(), !level);

            zassert_true(port.IsOutput(1), "stopped being an output");
            zassert_true(port.IsOutput(4), "stopped being an output");
        }
    }
}

ZTEST(gpio, test_an_output_that_cannot_be_read_yet_is_an_error)
{
    Gpio pin(OnPort(1));
    bool isSet = false;

    zassert_equal(pin.Set(true), ReturnCode::Success);

    port.BothWaysError = -EIO;
    zassert_not_equal(pin.IsSet(isSet), ReturnCode::Success);

    port.BothWaysError = 0;
    zassert_equal(pin.IsSet(isSet), ReturnCode::Success);
    zassert_true(isSet);
}

ZTEST(gpio, test_an_output_that_is_not_read_stays_only_an_output)
{
    Gpio pin(OnPort(1));

    zassert_equal(pin.Set(true), ReturnCode::Success);
    zassert_equal(pin.Set(false), ReturnCode::Success);
    zassert_false(port.IsInput(1));
}

ZTEST(gpio, test_an_input_is_not_written)
{
    Gpio configured(OnPort(1));
    Gpio read(OnPort(4));
    bool isSet = false;

    zassert_equal(configured.Configure(GpioDirection::In), ReturnCode::Success);
    zassert_equal(configured.Set(true), ReturnCode::InvalidState);

    zassert_equal(read.IsSet(isSet), ReturnCode::Success);
    zassert_equal(read.Set(true), ReturnCode::InvalidState);

    zassert_false(port.IsHigh(1));
    zassert_false(port.IsHigh(4));
}

ZTEST(gpio, test_every_kind_of_output_is_written)
{
    for(auto direction : { GpioDirection::Out, GpioDirection::OutLow, GpioDirection::OutHigh,
        GpioDirection::OutInactive, GpioDirection::OutActive })
    {
        Gpio pin(OnPort(1));

        zassert_equal(pin.Configure(direction), ReturnCode::Success);
        zassert_equal(pin.Set(true), ReturnCode::Success);
        zassert_true(port.IsHigh(1));
        zassert_equal(pin.Set(false), ReturnCode::Success);
        zassert_false(port.IsHigh(1));
    }
}

ZTEST(gpio, test_configuring_a_pin_again_changes_nothing)
{
    Gpio pin(OnPort(1));

    zassert_equal(pin.Configure(GpioDirection::OutInactive), ReturnCode::Success);
    zassert_equal(pin.Set(true), ReturnCode::Success);

    zassert_equal(pin.Configure(GpioDirection::OutInactive), ReturnCode::Success);
    zassert_true(port.IsHigh(1), "written again");

    zassert_equal(pin.Configure(GpioDirection::In), ReturnCode::InvalidState);
    zassert_true(port.IsOutput(1));
}

ZTEST(gpio, test_a_disconnected_pin_is_not_written)
{
    Gpio pin(OnPort(1));

    zassert_equal(pin.Configure(GpioDirection::Disconnected), ReturnCode::Success);
    zassert_equal(pin.Set(true), ReturnCode::InvalidState);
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

ZTEST(gpio, test_a_pin_is_written)
{
    Gpio pin(OnPort(1));
    Gpio activeLow(OnPort(4, GPIO_ACTIVE_LOW));

    for(bool value : { true, false, true })
    {
        zassert_equal(pin.Set(value), ReturnCode::Success);
        zassert_equal(port.IsHigh(1), value);

        zassert_equal(activeLow.Set(value), ReturnCode::Success);
        zassert_equal(port.IsHigh(4), !value);
    }

    zassert_true(port.IsOutput(1));
    zassert_true(port.IsOutput(4));
}

ZTEST(gpio, test_pins_with_and_without_interrupts_are_read_together)
{
    Gpio pin(OnPort(1));
    GpioInterrupt gpio(OnPort(4), HandlerContext::Interrupt);
    Array<bool, 2> set;

    port.Set(4, true);
    zassert_equal(Gpio::AreSet(set, pin, gpio), ReturnCode::Success);
    zassert_false(set.Get<0>());
    zassert_true(set.Get<1>());

    zassert_equal(Gpio::AreSet(set, gpio, pin), ReturnCode::Success);
    zassert_true(set.Get<0>());
    zassert_false(set.Get<1>());

    zassert_equal(port.Reads, 2);
}

ZTEST(gpio, test_an_interrupt_needs_a_configured_pin)
{
    GpioInterrupt gpio(spec, HandlerContext::SystemWorkQueue);

    zassert_equal(gpio.ConfigureInterrupt(), ReturnCode::InvalidState);
}

ZTEST(gpio, test_an_interrupt_is_handled_at_once_or_on_a_work_queue)
{
    zassert_equal(queue.Start(), ReturnCode::Success);

    GpioInterrupt direct(OnPort(1), HandlerContext::Interrupt);
    GpioInterrupt scheduled(OnPort(1), HandlerContext::SystemWorkQueue);
    GpioInterrupt queued(OnPort(1), queue);
    GpioInterrupt unspecified(OnPort(1));
    Array<Listener, 4> listeners = {};

    zassert_equal(direct.Interrupt.Subscribe<&Listener::OnInterrupt>(&listeners.Get<0>()), ReturnCode::Success);
    zassert_equal(scheduled.Interrupt.Subscribe<&Listener::OnInterrupt>(&listeners.Get<1>()), ReturnCode::Success);
    zassert_equal(queued.Interrupt.Subscribe<&Listener::OnInterrupt>(&listeners.Get<2>()), ReturnCode::Success);
    zassert_equal(unspecified.Interrupt.Subscribe<&Listener::OnInterrupt>(&listeners.Get<3>()), ReturnCode::Success);

    // The first read configures the pin, as Configure does.
    bool isSet = false;
    for(auto* gpio : { &direct, &scheduled, &queued, &unspecified })
    {
        zassert_equal(gpio->IsSet(isSet), ReturnCode::Success);
        zassert_equal(gpio->ConfigureInterrupt(), ReturnCode::Success);
    }

    port.Set(1, true);
    zassert_equal(listeners.Get<0>().Count, 1);
    zassert_equal(listeners.Get<0>().Thread, k_current_get());

    Clock::Sleep(Debounce);
    zassert_equal(listeners.Get<1>().Count, 1);
    zassert_equal(listeners.Get<1>().Thread, k_work_queue_thread_get(&k_sys_work_q));
    zassert_equal(listeners.Get<2>().Count, 1);
    zassert_not_equal(listeners.Get<2>().Thread, k_current_get());
    zassert_not_equal(listeners.Get<2>().Thread, k_work_queue_thread_get(&k_sys_work_q));
    zassert_equal(listeners.Get<3>().Count, 1);
    zassert_equal(listeners.Get<3>().Thread, k_work_queue_thread_get(&k_sys_work_q));
}

ZTEST(gpio, test_older_forms_handle_an_interrupt_where_they_did)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    GpioInterrupt direct(OnPort(1), false);
    GpioInterrupt scheduled(OnPort(1), true);
#pragma GCC diagnostic pop
    Array<Listener, 2> listeners = {};

    zassert_equal(direct.Interrupt.Subscribe<&Listener::OnInterrupt>(&listeners.Get<0>()), ReturnCode::Success);
    zassert_equal(scheduled.Interrupt.Subscribe<&Listener::OnInterrupt>(&listeners.Get<1>()), ReturnCode::Success);

    for(auto* gpio : { &direct, &scheduled })
    {
        zassert_equal(gpio->Configure(GpioDirection::In), ReturnCode::Success);
        zassert_equal(gpio->ConfigureInterrupt(), ReturnCode::Success);
    }

    port.Set(1, true);
    zassert_equal(listeners.Get<0>().Thread, k_current_get());

    Clock::Sleep(Debounce);
    zassert_equal(listeners.Get<1>().Thread, k_work_queue_thread_get(&k_sys_work_q));
}

ZTEST(gpio, test_an_interrupt_configured_again_is_still_handled_once)
{
    GpioInterrupt gpio(spec, HandlerContext::SystemWorkQueue);
    Listener listener;

    zassert_equal(gpio.Interrupt.Subscribe<&Listener::OnInterrupt>(&listener), ReturnCode::Success);
    zassert_equal(gpio.Configure(GpioDirection::In), ReturnCode::Success);

    for(auto mode : { GpioInterruptMode::OnActive, GpioInterruptMode::OnInactive, GpioInterruptMode::Both })
    {
        zassert_equal(gpio.ConfigureInterrupt(mode), ReturnCode::Success);
    }

    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    zassert_equal(listener.Count, 1);

    port.Set(Pin, false);
    Clock::Sleep(Debounce);
    zassert_equal(listener.Count, 2);
}

ZTEST(gpio, test_a_destroyed_interrupt_leaves_the_driver)
{
    Listener listener;

    for(auto context : { HandlerContext::Interrupt, HandlerContext::SystemWorkQueue })
    {
        std::optional<GpioInterrupt> gpio(std::in_place, spec, context);

        zassert_equal(gpio->Interrupt.Subscribe<&Listener::OnInterrupt>(&listener), ReturnCode::Success);
        zassert_equal(gpio->Configure(GpioDirection::In), ReturnCode::Success);
        zassert_equal(gpio->ConfigureInterrupt(), ReturnCode::Success);
        zassert_true(port.HasCallback());

        gpio.reset();
        zassert_false(port.HasCallback(), "the driver can still call it");
        zassert_false(port.IsInterruptOn());

        port.Set(Pin, true);
        port.Set(Pin, false);
        Clock::Sleep(Debounce);
        zassert_equal(listener.Count, 0);
    }
}

ZTEST(gpio, test_an_interrupt_leaves_a_driver_whose_bus_fails)
{
    std::optional<GpioInterrupt> gpio(std::in_place, spec, HandlerContext::Interrupt);

    zassert_equal(gpio->Configure(GpioDirection::In), ReturnCode::Success);
    zassert_equal(gpio->ConfigureInterrupt(), ReturnCode::Success);

    port.Error = -EIO;
    gpio.reset();
    zassert_false(port.HasCallback(), "the driver can still call it");
}

ZTEST(gpio, test_disabling_an_interrupt_waits_for_its_handler)
{
    struct SlowListener
    {
        uint32_t Starts = 0;
        uint32_t Finishes = 0;

        ReturnCode OnInterrupt()
        {
            Starts++;
            Clock::Sleep(Debounce);
            Finishes++;
            return ReturnCode::Success;
        }
    };

    GpioInterrupt gpio(spec, HandlerContext::SystemWorkQueue);
    SlowListener listener;

    zassert_equal(gpio.DisableInterrupt(), ReturnCode::Success, "it hasn't been configured");

    zassert_equal(gpio.Interrupt.Subscribe<&SlowListener::OnInterrupt>(&listener), ReturnCode::Success);
    zassert_equal(gpio.Configure(GpioDirection::In), ReturnCode::Success);
    zassert_equal(gpio.ConfigureInterrupt(), ReturnCode::Success);

    port.Set(Pin, true);
    Clock::Sleep(Debounce / 2);
    zassert_equal(listener.Starts, 1);
    zassert_equal(listener.Finishes, 0);

    zassert_equal(gpio.DisableInterrupt(), ReturnCode::Success);
    zassert_equal(listener.Finishes, 1, "didn't wait");

    port.Set(Pin, false);
    port.Set(Pin, true);
    Clock::Sleep(Debounce * 2);
    zassert_equal(listener.Starts, 1);

    zassert_equal(gpio.ConfigureInterrupt(), ReturnCode::Success);
    port.Set(Pin, false);
    port.Set(Pin, true);
    Clock::Sleep(Debounce * 2);
    zassert_equal(listener.Finishes, 2, "didn't come back");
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

ZTEST(button, test_a_button_initialized_again_carries_on)
{
    for(bool hasBothEdges : { true, false })
    {
        Button button(spec);
        Events events;

        port.HasBothEdges = hasBothEdges;
        events.Follow(button);

        port.Set(Pin, true);
        Clock::Sleep(Debounce);
        zassert_equal(button.Initialize(), ReturnCode::Success);

        port.Set(Pin, false);
        Clock::Sleep(Hold);
        zassert_equal(events.SingleClicked, 1);
        zassert_equal(events.GetCount(), 2);
    }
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

ZTEST(button, test_two_clicks_are_a_double_click)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    for(bool level : { true, false, true, false })
    {
        port.Set(Pin, level);
        Clock::Sleep(Debounce);
    }

    Clock::Sleep(Hold);
    zassert_equal(events.Pressed, 2);
    zassert_equal(events.DoubleClicked, 1);
    zassert_equal(events.GetCount(), 3);
}

ZTEST(button, test_a_glitch_is_not_another_press)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(Pin, true);
    Clock::Sleep(Debounce);

    for(uint32_t glitch = 0; glitch < 3; glitch++)
    {
        port.Set(Pin, false);
        k_busy_wait(100);
        port.Set(Pin, true);
        Clock::Sleep(Debounce);
    }

    port.Set(Pin, false);
    Clock::Sleep(Hold);
    zassert_equal(events.Pressed, 1, "pressed %u times", events.Pressed);
    zassert_equal(events.SingleClicked, 1);
    zassert_equal(events.GetCount(), 2);
}

ZTEST(button, test_a_glitch_does_not_put_off_a_hold)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(Pin, true);
    Clock::Sleep(Hold - Click);
    port.Set(Pin, false);
    k_busy_wait(100);
    port.Set(Pin, true);
    Clock::Sleep(Click);

    zassert_equal(events.Held, 1);
    zassert_equal(events.GetCount(), 2);
}

ZTEST(button, test_a_release_ends_a_hold)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    port.Set(Pin, false);

    // Down again as the first press would have become a hold, and too briefly to count as another.
    Clock::Sleep(TimeSpan::FromMilliseconds(3012) - Debounce);
    port.Set(Pin, true);
    Clock::Sleep(TimeSpan::FromMilliseconds(15));
    port.Set(Pin, false);

    Clock::Sleep(Hold);
    zassert_equal(events.Held, 0, "a press that had ended was a hold");
    zassert_equal(events.Pressed, 1);
    zassert_equal(events.GetCount(), 2);
}

ZTEST(button, test_a_button_works_on_a_port_that_interrupts_on_one_edge)
{
    Button button(spec);
    Events events;

    port.HasBothEdges = false;
    events.Follow(button);

    for(bool level : { true, false, true, false })
    {
        port.Set(Pin, level);
        Clock::Sleep(Debounce);
    }

    Clock::Sleep(Hold);
    zassert_equal(events.Pressed, 2);
    zassert_equal(events.DoubleClicked, 1);
    zassert_equal(events.GetCount(), 3);

    port.Set(Pin, true);
    Clock::Sleep(Hold);
    zassert_equal(events.Pressed, 3);
    zassert_equal(events.Held, 1);

    port.Set(Pin, false);
    Clock::Sleep(Click);
    auto reads = port.Reads;
    Clock::Sleep(Hold);
    zassert_equal(port.Reads, reads, "still polling");
}

ZTEST(button, test_events_come_from_the_system_work_queue)
{
    Button button(spec);
    Array<Listener, 3> listeners = {};

    zassert_equal(button.Pressed.Subscribe<&Listener::OnInterrupt>(&listeners.Get<0>()), ReturnCode::Success);
    zassert_equal(button.Held.Subscribe<&Listener::OnInterrupt>(&listeners.Get<1>()), ReturnCode::Success);
    zassert_equal(button.SingleClicked.Subscribe<&Listener::OnInterrupt>(&listeners.Get<2>()), ReturnCode::Success);
    zassert_equal(button.Initialize(), ReturnCode::Success);

    port.Set(Pin, true);
    Clock::Sleep(Hold);
    port.Set(Pin, false);
    Clock::Sleep(Debounce);
    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    port.Set(Pin, false);
    Clock::Sleep(Click);

    for(const auto& listener : listeners)
    {
        zassert_true(listener.Count > 0);
        zassert_equal(listener.Thread, k_work_queue_thread_get(&k_sys_work_q));
    }
}

ZTEST(button, test_a_destroyed_button_reports_nothing)
{
    std::optional<Button> button(std::in_place, spec);
    Events events;

    events.Follow(*button);

    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 1);

    port.Set(Pin, false);
    button.reset();
    zassert_false(port.HasCallback(), "the driver can still call it");

    port.Set(Pin, true);
    Clock::Sleep(Hold);
    zassert_equal(events.GetCount(), 1);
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

ZTEST(button, test_a_press_after_a_release_that_could_not_be_read_counts)
{
    Button button(spec);
    Events events;

    events.Follow(button);

    port.Set(Pin, true);
    Clock::Sleep(Debounce);

    port.Error = -EIO;
    port.Set(Pin, false);
    Clock::Sleep(Debounce);

    port.Error = 0;
    port.Set(Pin, true);
    Clock::Sleep(Debounce);
    zassert_equal(events.Pressed, 2);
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
