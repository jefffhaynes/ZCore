#include <errno.h>
#include <type_traits>
#include <zephyr/ztest.h>
#include "BluetoothLECharacteristic.h"
#include "Clock.h"
#include "MemoryMarshal.h"
#include "Setting.h"

using namespace ZCore;

// A type of an app's own.
enum class Mode : uint8_t
{
    Off,
    On,
    Automatic
};

template<>
struct ZCore::BluetoothLECodec<Mode>
{
    static constexpr uint8_t Encode(Mode mode)
    {
        return static_cast<uint8_t>(mode);
    }

    static constexpr Nullable<Mode> Decode(uint8_t data)
    {
        return data <= Encode(Mode::Automatic) ? Nullable<Mode>(static_cast<Mode>(data)) : Nullable<Mode>();
    }
};

namespace
{
    constexpr TimeSpan Cooldown = BluetoothLECharacteristicBase::DefaultUpdateCooldown;
    constexpr TimeSpan InsideCooldown = Cooldown / 5;
    constexpr TimeSpan PastCooldown = Cooldown * 2;

    // As a phone and a watch, each connected to the device.
    struct Client
    {
        bool IsSubscribed;
        int Error;
        uint32_t Notifications;
        float Last;

        bt_conn* GetConnection()
        {
            // Only ever compared, or given back to the functions below.
            return reinterpret_cast<bt_conn*>(this);
        }
    };

    Client phone;
    Client watch;

    Client& From(const bt_conn* connection)
    {
        return *reinterpret_cast<Client*>(const_cast<bt_conn*>(connection));
    }

    bool isSuspended;
    uint32_t saves;

    bt_uuid_128 uuid = {};
    bt_gatt_attr attribute = {};

    bt_gatt_attr* FindAttribute(const bt_uuid_128&)
    {
        return &attribute;
    }

    using Characteristic = BluetoothLECharacteristic<float>;

    Characteristic Create(float threshold = 0.01F)
    {
        return Characteristic(uuid, threshold, 0);
    }

    template<typename TData = float>
    TData ReadBack(BluetoothLECharacteristicBase& characteristic)
    {
        TData value = 0;
        uint32_t read = 0;

        zassert_equal(characteristic.Read(MemoryMarshal::AsBytes(value), read, 0), ReturnCode::Success);
        zassert_equal(read, sizeof(value));

        return value;
    }

    void Reset(void*)
    {
        saves = 0;
        phone = { .IsSubscribed = true };
        watch = { .IsSubscribed = true };

        isSuspended = false;
        BluetoothLECharacteristicBase::SetCallbacks(FindAttribute, [] { return isSuspended; });
        zassert_equal(BluetoothLEConnections.Set(0, phone.GetConnection()), ReturnCode::Success);
        zassert_equal(BluetoothLEConnections.Set(1, nullptr), ReturnCode::Success);

        // A new characteristic counts its cooldown from when the device started.
        Clock::Sleep(PastCooldown);
    }
}

extern "C"
{
    bool bt_gatt_is_subscribed(struct bt_conn* connection, const struct bt_gatt_attr*, uint16_t)
    {
        return From(connection).IsSubscribed;
    }

    int bt_gatt_notify_cb(struct bt_conn* connection, struct bt_gatt_notify_params* parameters)
    {
        auto& client = From(connection);

        if(client.Error != 0)
        {
            return client.Error;
        }

        client.Notifications++;

        auto last = MemoryMarshal::AsBytes(client.Last);
        auto rc = Span<const uint8_t>(static_cast<const uint8_t*>(parameters->data), parameters->len).CopyTo(last);
        zassert_equal(rc, ReturnCode::Success);

        return 0;
    }

    const char* bt_get_name(void)
    {
        // As long as the value a client keeps.
        return "Name";
    }

    int bt_set_name(const char*)
    {
        return 0;
    }

    int settings_save_one(const char*, const void*, size_t)
    {
        saves++;
        return 0;
    }

    int settings_delete(const char*)
    {
        return 0;
    }
}

// Its timer holds a pointer to it.
static_assert(!std::is_copy_constructible_v<Characteristic> && !std::is_copy_assignable_v<Characteristic>);

ZTEST_SUITE(bluetooth, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(bluetooth, test_a_change_is_sent_once)
{
    auto characteristic = Create();

    for(uint32_t update = 0; update < 5; update++)
    {
        zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
        Clock::Sleep(PastCooldown);
    }

    zassert_equal(phone.Notifications, 1);
    zassert_equal(phone.Last, 0.5F);
}

ZTEST(bluetooth, test_a_change_within_the_threshold_is_read_but_not_sent)
{
    auto characteristic = Create(0.1F);

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(0.55F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
    zassert_equal(ReadBack(characteristic), 0.55F);

    // It's from what was sent that a change is measured, so that a slow one isn't missed.
    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(0.62F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.62F);
}

ZTEST(bluetooth, test_a_threshold_of_zero_sends_every_change_and_no_more)
{
    auto characteristic = Create(0);

    for(float value : { 0.5F, 0.5F, 0.5001F, 0.5001F })
    {
        zassert_equal(characteristic.Update(value), ReturnCode::Success);
        Clock::Sleep(PastCooldown);
    }

    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.5001F);
}

ZTEST(bluetooth, test_the_last_change_within_the_cooldown_is_sent_after_it)
{
    auto characteristic = Create();

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);

    for(float value : { 0.6F, 0.7F, 0.8F })
    {
        Clock::Sleep(InsideCooldown);
        zassert_equal(characteristic.Update(value), ReturnCode::Success);
        zassert_equal(phone.Notifications, 1, "sent inside the cooldown");
        zassert_equal(ReadBack(characteristic), value);
    }

    Clock::Sleep(Cooldown);
    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.8F);

    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2, "sent again");
}

ZTEST(bluetooth, test_a_change_that_goes_back_within_the_cooldown_is_still_right)
{
    auto characteristic = Create();

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);

    Clock::Sleep(PastCooldown);
    zassert_equal(phone.Last, 0.5F);
}

ZTEST(bluetooth, test_whoever_made_a_change_within_the_cooldown_is_not_sent_it)
{
    auto characteristic = Create();

    zassert_equal(BluetoothLEConnections.Set(1, watch.GetConnection()), ReturnCode::Success);

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    zassert_equal(characteristic.Update(0.8F, phone.GetConnection()), ReturnCode::Success);
    Clock::Sleep(PastCooldown);

    zassert_equal(phone.Notifications, 1);
    zassert_equal(watch.Notifications, 2);
    zassert_equal(watch.Last, 0.8F);
}

ZTEST(bluetooth, test_updates_are_no_closer_than_the_cooldown)
{
    auto characteristic = Create();
    auto start = Clock::GetUptime();

    for(uint32_t update = 1; update <= 100; update++)
    {
        zassert_equal(characteristic.Update(update / 100.0F), ReturnCode::Success);
        Clock::Sleep(InsideCooldown);
    }

    auto cooldowns = static_cast<uint32_t>((Clock::GetUptime() - start) / Cooldown);
    Clock::Sleep(PastCooldown);

    zassert_between_inclusive(phone.Notifications, cooldowns / 2, cooldowns + 2, "sent %u times in %u cooldowns",
        phone.Notifications, cooldowns);
    zassert_equal(phone.Last, 1.0F);
}

ZTEST(bluetooth, test_a_forced_update_skips_the_cooldown)
{
    auto characteristic = Create();

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(characteristic.Update(0.8F, UpdateMode::Force), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.8F);

    zassert_equal(characteristic.Update(0.8F, phone.GetConnection(), UpdateMode::Force), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2, "sent back to the one it came from");
}

ZTEST(bluetooth, test_a_bool_still_forces_an_update)
{
    auto characteristic = Create();

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    zassert_equal(characteristic.Update(0.8F, nullptr, false), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
    zassert_equal(characteristic.Update(0.8F, nullptr, true), ReturnCode::Success);
#pragma GCC diagnostic pop
    zassert_equal(phone.Notifications, 2);
}

ZTEST(bluetooth, test_a_change_the_stack_refuses_is_sent_once_it_can_be)
{
    auto characteristic = Create();

    phone.Error = -ENOMEM;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    Clock::Sleep(Cooldown * 5);
    zassert_equal(phone.Notifications, 0);

    phone.Error = 0;
    Clock::Sleep(PastCooldown);
    zassert_equal(phone.Notifications, 1);
    zassert_equal(phone.Last, 0.8F);

    Clock::Sleep(Cooldown * 5);
    zassert_equal(phone.Notifications, 1, "sent again");
}

ZTEST(bluetooth, test_a_change_refused_for_a_client_that_leaves_is_given_up)
{
    auto characteristic = Create();

    phone.Error = -ENOTCONN;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(BluetoothLEConnections.Set(0, nullptr), ReturnCode::Success);
    Clock::Sleep(PastCooldown);

    phone.Error = 0;
    zassert_equal(BluetoothLEConnections.Set(0, phone.GetConnection()), ReturnCode::Success);
    Clock::Sleep(PastCooldown);
    zassert_equal(phone.Notifications, 0, "still trying");
}

ZTEST(bluetooth, test_a_change_the_stack_refuses_goes_with_the_next_update)
{
    auto characteristic = Create();

    for(auto mode : { UpdateMode::Throttled, UpdateMode::Force })
    {
        phone.Notifications = 0;
        phone.Error = -ENOMEM;
        float value = mode == UpdateMode::Force ? 0.3F : 0.8F;

        zassert_equal(characteristic.Update(value, mode), ReturnCode::Success,
            "stopped its caller over a notification");
        zassert_equal(ReadBack(characteristic), value);

        phone.Error = 0;
        Clock::Sleep(PastCooldown);
        zassert_equal(characteristic.Update(value), ReturnCode::Success);
        zassert_equal(phone.Notifications, 1);
        zassert_equal(phone.Last, value);

        Clock::Sleep(PastCooldown);
    }
}

ZTEST(bluetooth, test_a_change_refused_for_one_client_still_goes_to_the_other)
{
    auto characteristic = Create();

    zassert_equal(BluetoothLEConnections.Set(1, watch.GetConnection()), ReturnCode::Success);

    phone.Error = -ENOMEM;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(watch.Notifications, 1);

    phone.Error = 0;
    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
    zassert_equal(phone.Last, 0.8F);
}

ZTEST(bluetooth, test_a_client_that_subscribes_gets_a_change_nobody_was_sent)
{
    auto characteristic = Create();

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    Clock::Sleep(PastCooldown);

    phone.IsSubscribed = false;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
    Clock::Sleep(PastCooldown);

    // Back to what was last sent, though the client may have read 0.8 since.
    phone.IsSubscribed = true;
    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.5F);
}

ZTEST(bluetooth, test_a_change_while_suspended_goes_after_it)
{
    auto characteristic = Create();

    isSuspended = true;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 0);

    isSuspended = false;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
}

ZTEST(bluetooth, test_a_change_while_suspended_is_sent_without_another_update)
{
    auto characteristic = Create();

    isSuspended = true;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    Clock::Sleep(TimeSpan::FromSeconds(3));
    zassert_equal(phone.Notifications, 0);

    isSuspended = false;
    Clock::Sleep(TimeSpan::FromSeconds(2));
    zassert_equal(phone.Notifications, 1);
    zassert_equal(phone.Last, 0.8F);
}

ZTEST(bluetooth, test_an_update_before_there_is_a_stack_is_no_error)
{
    auto characteristic = Create();

    BluetoothLECharacteristicBase::SetCallbacks(nullptr, nullptr);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(ReadBack(characteristic), 0.8F);

    BluetoothLECharacteristicBase::SetCallbacks(FindAttribute, nullptr);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
}

ZTEST(bluetooth, test_whoever_made_a_change_is_not_sent_it)
{
    auto characteristic = Create();

    zassert_equal(BluetoothLEConnections.Set(1, watch.GetConnection()), ReturnCode::Success);

    zassert_equal(characteristic.Update(0.8F, phone.GetConnection()), ReturnCode::Success);
    zassert_equal(phone.Notifications, 0);
    zassert_equal(watch.Notifications, 1);

    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(0.8F, phone.GetConnection()), ReturnCode::Success);
    zassert_equal(phone.Notifications + watch.Notifications, 1);
}

ZTEST(bluetooth, test_a_switch_is_sent_when_it_changes)
{
    BluetoothLECharacteristic<bool> characteristic(uuid, false, false);

    zassert_equal(characteristic.Update(true), ReturnCode::Success);
    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(true), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
    zassert_equal(characteristic.Update(false), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2);
}

ZTEST(bluetooth, test_a_setting_without_a_setter_is_not_written)
{
    BluetoothLESettingCharacteristic<float> characteristic(uuid, [] { return 0.5F; });
    const float value = 0.9F;

    auto rc = characteristic.Write(MemoryMarshal::AsConstBytes(value), phone.GetConnection());
    zassert_equal(rc, ReturnCode::NotSupported);
}

ZTEST(bluetooth, test_a_setting_is_read_and_written_by_clients)
{
    static Setting<float> level("level", 0.5F, Range<float>(0, 1));
    BluetoothLESettingCharacteristic<float> characteristic(uuid, level);
    const float tooHigh = 1.5F;

    zassert_equal(level.Reset(), ReturnCode::Success);
    zassert_equal(BluetoothLEConnections.Set(1, watch.GetConnection()), ReturnCode::Success);
    zassert_equal(ReadBack(characteristic), 0.5F);

    auto data = MemoryMarshal::AsConstBytes(tooHigh);
    zassert_equal(characteristic.Write(data, phone.GetConnection()), ReturnCode::Success);
    zassert_equal(saves, 1);
    zassert_equal(level.Get(), 1.0F);
    zassert_equal(ReadBack(characteristic), 1.0F);
    zassert_equal(watch.Last, 1.0F, "sent as it was written, not as it was saved");
    zassert_equal(phone.Notifications, 0);

    Clock::Sleep(PastCooldown);
    zassert_equal(level.Set(0.2F), ReturnCode::Success);
    zassert_equal(characteristic.TriggerUpdate(), ReturnCode::Success);
    zassert_equal(phone.Last, 0.2F);
}

ZTEST(bluetooth, test_a_setting_of_a_unit_is_sent_in_that_unit)
{
    static Setting<Angle> angle("angle", Angle::FromDegrees(40));
    BluetoothLESettingCharacteristic<Angle> characteristic(uuid, angle);
    const float degrees = 90;

    zassert_within(ReadBack(characteristic), 40.0F, 0.001F);

    auto data = MemoryMarshal::AsConstBytes(degrees);
    zassert_equal(characteristic.Write(data, phone.GetConnection()), ReturnCode::Success);
    zassert_within(angle.Get().ToRadians(), 1.5708F, 0.001F);
}

ZTEST(bluetooth, test_a_type_of_the_apps_own_goes_by_its_codec)
{
    BluetoothLECharacteristic<Mode> characteristic(uuid, Mode::Off, Mode::Off);
    const uint8_t automatic = 2;
    const uint8_t unknown = 3;
    const float tooLong = 1;

    zassert_equal(characteristic.Update(Mode::On), ReturnCode::Success);
    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(Mode::On), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
    zassert_equal(ReadBack<uint8_t>(characteristic), 1);

    auto connection = phone.GetConnection();
    zassert_equal(characteristic.Write(MemoryMarshal::AsConstBytes(automatic), connection), ReturnCode::Success);
    zassert_equal(ReadBack<uint8_t>(characteristic), 2);

    zassert_equal(characteristic.Write(MemoryMarshal::AsConstBytes(unknown), connection), ReturnCode::InvalidData);
    zassert_equal(characteristic.Write(MemoryMarshal::AsConstBytes(tooLong), connection), ReturnCode::InvalidLength);
    zassert_equal(ReadBack<uint8_t>(characteristic), 2);
}

ZTEST(bluetooth, test_a_clients_write_goes_to_the_other_client)
{
    static float setting;
    setting = 0;

    auto characteristic = Create();
    BluetoothLESettingCharacteristic<float> settingCharacteristic(uuid, [] { return setting; },
        [](float value) { setting = value; return ReturnCode::Success; });

    zassert_equal(BluetoothLEConnections.Set(1, watch.GetConnection()), ReturnCode::Success);

    const float value = 0.8F;
    auto data = MemoryMarshal::AsConstBytes(value);

    zassert_equal(characteristic.Write(data, phone.GetConnection()), ReturnCode::Success);
    zassert_equal(watch.Notifications, 1);
    zassert_equal(watch.Last, value);

    zassert_equal(settingCharacteristic.Write(data, phone.GetConnection()), ReturnCode::Success);
    zassert_equal(watch.Notifications, 2);

    zassert_equal(phone.Notifications, 0, "sent its own value back");
}

ZTEST(bluetooth, test_a_setting_or_a_name_within_the_cooldown_is_sent_after_it)
{
    static float setting;
    setting = 0.5F;

    BluetoothLESettingCharacteristic<float> settingCharacteristic(uuid, [] { return setting; });
    BluetoothLENameCharacteristic nameCharacteristic(uuid);

    zassert_equal(settingCharacteristic.TriggerUpdate(), ReturnCode::Success);
    setting = 0.8F;
    zassert_equal(settingCharacteristic.TriggerUpdate(), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);

    Clock::Sleep(PastCooldown);
    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.8F);

    zassert_equal(nameCharacteristic.TriggerUpdate(), ReturnCode::Success);
    zassert_equal(nameCharacteristic.TriggerUpdate(), ReturnCode::Success);
    zassert_equal(phone.Notifications, 3);

    Clock::Sleep(PastCooldown);
    zassert_equal(phone.Notifications, 4);
}

ZTEST(bluetooth, test_a_clients_write_is_sent_once_when_a_handler_sends_it_too)
{
    struct Handler
    {
        BluetoothLECharacteristic<float>& Target;

        ReturnCode OnUpdated(float value, void* connection)
        {
            return Target.Update(value, connection);
        }
    };

    auto characteristic = Create();
    Handler handler{characteristic};
    const float value = 0.8F;

    zassert_equal(BluetoothLEConnections.Set(1, watch.GetConnection()), ReturnCode::Success);
    zassert_equal(characteristic.Updated.Subscribe<&Handler::OnUpdated>(&handler), ReturnCode::Success);

    zassert_equal(characteristic.Write(MemoryMarshal::AsConstBytes(value), phone.GetConnection()), ReturnCode::Success);
    Clock::Sleep(PastCooldown);
    zassert_equal(watch.Notifications, 1);
}

ZTEST(bluetooth, test_a_value_a_client_wrote_over_is_sent_to_it_when_it_comes_back)
{
    auto characteristic = Create();
    const float value = 0.8F;

    zassert_equal(characteristic.Update(0.2F), ReturnCode::Success);
    Clock::Sleep(PastCooldown);

    zassert_equal(characteristic.Write(MemoryMarshal::AsConstBytes(value), phone.GetConnection()), ReturnCode::Success);
    Clock::Sleep(PastCooldown);
    zassert_equal(phone.Notifications, 1);

    zassert_equal(characteristic.Update(0.2F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2, "the client still has what it wrote");
    zassert_equal(phone.Last, 0.2F);
}
