#include <errno.h>
#include <zephyr/ztest.h>
#include "BluetoothLECharacteristic.h"
#include "Clock.h"
#include "MemoryMarshal.h"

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

    float ReadBack(Characteristic& characteristic)
    {
        float value = 0;
        uint32_t read = 0;

        zassert_equal(characteristic.Read(MemoryMarshal::AsBytes(value), read, 0), ReturnCode::Success);
        zassert_equal(read, sizeof(value));

        return value;
    }

    void Reset(void*)
    {
        phone = { .IsSubscribed = true };
        watch = { .IsSubscribed = true };

        ImageManager::IsRunning = false;
        BluetoothLECharacteristicBase::SetFindAttributeCallback(FindAttribute);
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
        return "";
    }

    int bt_set_name(const char*)
    {
        return 0;
    }
}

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

ZTEST(bluetooth, test_a_change_the_cooldown_drops_goes_with_the_next_update)
{
    auto characteristic = Create();

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    Clock::Sleep(InsideCooldown);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1, "sent inside the cooldown");
    zassert_equal(ReadBack(characteristic), 0.8F);

    Clock::Sleep(PastCooldown);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.8F);
}

ZTEST(bluetooth, test_a_forced_update_skips_the_cooldown)
{
    auto characteristic = Create();

    zassert_equal(characteristic.Update(0.5F), ReturnCode::Success);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(characteristic.Update(0.8F, nullptr, true), ReturnCode::Success);
    zassert_equal(phone.Notifications, 2);
    zassert_equal(phone.Last, 0.8F);
}

ZTEST(bluetooth, test_a_change_the_stack_refuses_goes_with_the_next_update)
{
    auto characteristic = Create();

    for(bool isForced : { false, true })
    {
        phone.Notifications = 0;
        phone.Error = -ENOMEM;
        float value = isForced ? 0.3F : 0.8F;

        zassert_equal(characteristic.Update(value, nullptr, isForced), ReturnCode::Success,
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

ZTEST(bluetooth, test_a_change_during_a_firmware_update_goes_after_it)
{
    auto characteristic = Create();

    ImageManager::IsRunning = true;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 0);

    ImageManager::IsRunning = false;
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(phone.Notifications, 1);
}

ZTEST(bluetooth, test_an_update_before_there_is_a_stack_is_no_error)
{
    auto characteristic = Create();

    BluetoothLECharacteristicBase::SetFindAttributeCallback(nullptr);
    zassert_equal(characteristic.Update(0.8F), ReturnCode::Success);
    zassert_equal(ReadBack(characteristic), 0.8F);

    BluetoothLECharacteristicBase::SetFindAttributeCallback(FindAttribute);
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
