#pragma once

#include "ReturnCode.h"
#include "MemoryMarshal.h"
#include "Clock.h"
#include "CriticalSection.h"
#include "CoreString.h"
#include "EventHandler.h"
#include "BluetoothLECodec.h"
#include "BluetoothLEConnections.h"
#include "Nullable.h"
#include "Timer.h"
#include "UpdateMode.h"

#include <algorithm>
#include <concepts>
#include <utility>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/gatt.h>

namespace ZCore
{

class BluetoothLECharacteristicBase
{
public:
    typedef bt_gatt_attr* (*FindAttributeCallback)(const bt_uuid_128& uuid);
    typedef bool (*IsSuspendedCallback)();

    static constexpr TimeSpan DefaultUpdateCooldown = TimeSpan::FromMilliseconds(50);

    BluetoothLECharacteristicBase(bt_uuid_128& uuid, TimeSpan updateCooldown = DefaultUpdateCooldown) : 
        _uuid(uuid), _updateCooldown(updateCooldown), _attribute(nullptr)
    {
        // Nobody else subscribes to it, so there's room.
        (void) _resendTimer.Expired.Subscribe<&BluetoothLECharacteristicBase::OnResend>(this);
    }

    BluetoothLECharacteristicBase(const BluetoothLECharacteristicBase&) = delete;
    BluetoothLECharacteristicBase& operator=(const BluetoothLECharacteristicBase&) = delete;
    BluetoothLECharacteristicBase(BluetoothLECharacteristicBase&&) = delete;
    BluetoothLECharacteristicBase& operator=(BluetoothLECharacteristicBase&&) = delete;

    // Notifications wait while isSuspended returns true, as during a firmware update. It can be null.
    static void SetCallbacks(FindAttributeCallback findAttribute, IsSuspendedCallback isSuspended)
    {
        _findAttributeCallback = findAttribute;
        _isSuspendedCallback = isSuspended;
    }

    virtual ReturnCode Read(Span<uint8_t> data, uint32_t& read, uint16_t offset) = 0;
    virtual ReturnCode Write(Span<const uint8_t> data, const bt_conn* connection) = 0;

protected:
    static ReturnCode ReadData(Span<const uint8_t> source, Span<uint8_t> destination, uint32_t& read, uint16_t offset)
    {
        auto chunk = source.Skip(offset).Take(destination.GetLength());
        auto rc = chunk.CopyTo(destination);
        CHECK_RETURN_CODE(rc);

        read = chunk.GetLength();

        return ReturnCode::Success;
    }

    // Whether the last Notify reached everyone subscribed, and there was someone, which its result doesn't say.
    constexpr bool IsDelivered() const
    {
        return _isDelivered;
    }

    // How often Notify has been called.
    constexpr uint32_t GetNotifyCount() const
    {
        return _notifyCount;
    }

    // Sends the value as it is now, since the last Notify didn't reach everyone. Called on the system work queue.
    virtual ReturnCode Resend(void*)
    {
        return ReturnCode::Success;
    }

    ReturnCode Notify(Span<const uint8_t> data, void* originator, UpdateMode mode = UpdateMode::Throttled)
    {
        _isDelivered = false;
        _notifyCount++;

        if(_attribute == nullptr)
        {
            // No attribute lookup registered means the Bluetooth stack isn't up
            // (not yet, or not in this build). Nothing to notify; not an error,
            // so sensors can start pushing before BLE initialises.
            if (_findAttributeCallback == nullptr)
            {
                return ReturnCode::Success;
            }

            _attribute = GetAttribute();

            if (_attribute == nullptr)
            {
                return ReturnCode::NotFound;
            }
        }

        if (_isSuspendedCallback != nullptr && _isSuspendedCallback())
        {
            return HasSubscriber() ? ResendAfter(SuspendedRetry, originator) : ReturnCode::Success;
        }

        auto cooldown = _lastUpdate + _updateCooldown - Clock::GetUptime();

        if(mode != UpdateMode::Force && cooldown > TimeSpan::Zero())
        {
            return HasSubscriber() ? ResendAfter(cooldown, originator) : ReturnCode::Success;
        }

        bool hasSubscriber = false;
        bool isRefused = false;

        for(auto* connection : BluetoothLEConnections)
        {
            if(!IsSubscribed(connection))
            {
                continue;
            }

            hasSubscriber = true;

            if(connection != originator && !TryNotify(data, connection))
            {
                isRefused = true;
            }
        }

        _isDelivered = hasSubscriber && !isRefused;
        _lastUpdate = Clock::GetUptime();

        return isRefused ? ResendAfter(DefaultUpdateCooldown, originator) : ReturnCode::Success;
    }

    [[deprecated("Pass UpdateMode::Force in place of true, or nothing in place of false.")]]
    ReturnCode Notify(Span<const uint8_t> data, void* originator, bool force)
    {
        return Notify(data, originator, force ? UpdateMode::Force : UpdateMode::Throttled);
    }

private:
    static constexpr TimeSpan SuspendedRetry = TimeSpan::FromSeconds(1);

    static FindAttributeCallback _findAttributeCallback;
    static IsSuspendedCallback _isSuspendedCallback;

    bt_uuid_128& _uuid;
    TimeSpan _updateCooldown;
    TimeSpan _lastUpdate;
    bt_gatt_attr* _attribute;
    bool _isDelivered = false;
    uint32_t _notifyCount = 0;
    Timer _resendTimer{HandlerContext::SystemWorkQueue};
    void* _resendOriginator = nullptr;

    ReturnCode ResendAfter(TimeSpan delay, void* originator)
    {
        _resendOriginator = originator;

        return _resendTimer.IsRunning() ? ReturnCode::Success : _resendTimer.Start(delay);
    }

    ReturnCode OnResend()
    {
        return _isDelivered ? ReturnCode::Success : Resend(_resendOriginator);
    }

    bool IsSubscribed(bt_conn* connection) const
    {
        // bt_gatt_is_subscribed() dereferences a null connection.
        return connection != nullptr && bt_gatt_is_subscribed(connection, _attribute, BT_GATT_CCC_NOTIFY);
    }

    bool HasSubscriber() const
    {
        return std::ranges::any_of(BluetoothLEConnections,
            [this](auto* connection) { return IsSubscribed(connection); });
    }

    bt_gatt_attr* GetAttribute()
    {
        if (_findAttributeCallback == nullptr)
        {
            return nullptr;
        }

        return _findAttributeCallback(_uuid);
    }

    // The stack refuses one when it's out of buffers, or the connection has just gone.
    bool TryNotify(Span<const uint8_t> data, bt_conn* connection)
    {
        bt_gatt_notify_params parameters
        {
            .uuid = nullptr,
            .attr = _attribute,
            .data = data.GetData(),
            .len = (uint16_t) data.GetLength(),
            .func = nullptr,
        };

        return bt_gatt_notify_cb(connection, &parameters) == 0;
    }
};

inline BluetoothLECharacteristicBase::FindAttributeCallback BluetoothLECharacteristicBase::_findAttributeCallback = nullptr;
inline BluetoothLECharacteristicBase::IsSuspendedCallback BluetoothLECharacteristicBase::_isSuspendedCallback = nullptr;

template<typename TValue>
class BluetoothLEValueCharacteristic : public BluetoothLECharacteristicBase
{
    typedef BluetoothLECodec<TValue> Codec;
    typedef decltype(Codec::Encode(std::declval<TValue>())) TData;

public:
    BluetoothLEValueCharacteristic(bt_uuid_128& uuid, TimeSpan updateCooldown = DefaultUpdateCooldown) : 
        BluetoothLECharacteristicBase(uuid, updateCooldown)
    {
    }

    ReturnCode Write(Span<const uint8_t> data, const bt_conn* connection) override
    {
        TValue value;
        auto rc = Convert(data, value);
        CHECK_RETURN_CODE(rc);

        rc = SetValue(value);
        CHECK_RETURN_CODE(rc);

        // Report what was actually stored, not what was written: a setting-backed
        // characteristic may have constrained the value, and the handler must
        // apply the same value the client will read back.
        Nullable<TValue> stored;
        rc = GetValue(stored);
        CHECK_RETURN_CODE(rc);

        auto latest = stored.HasValue() ? stored.GetValue() : value;
        auto notifyCount = GetNotifyCount();
        auto handled = Updated.Invoke(latest, (void*) connection);

        // For the other clients, unless a handler has done it.
        if (GetNotifyCount() == notifyCount)
        {
            rc = Send(latest, (void*) connection, UpdateMode::Throttled);
            Debug::WriteIfError(rc);
        }

        return handled;
    }

    ReturnCode Read(Span<uint8_t> data, uint32_t& read, uint16_t offset) override
    {
        Nullable<TValue> value;
        auto rc = GetValue(value);
        CHECK_RETURN_CODE(rc);

        if (!value.HasValue())
        {
            return ReturnCode::NotFound;
        }

        return ConvertBack(value.GetValue(), data, read, offset);
    }

    EventHandler<TValue, void*> Updated;

protected:
    virtual ReturnCode GetValue(Nullable<TValue>& value) = 0;
    virtual ReturnCode SetValue(TValue value) = 0;

    virtual ReturnCode Send(TValue value, void* originator, UpdateMode mode)
    {
        return Notify(value, originator, mode);
    }

    ReturnCode Resend(void* originator) override
    {
        Nullable<TValue> value;
        auto rc = GetValue(value);
        CHECK_RETURN_CODE(rc);

        return value.HasValue() ? Send(value.GetValue(), originator, UpdateMode::Force) : ReturnCode::Success;
    }

    static constexpr ReturnCode CopyExact(Span<const uint8_t> data, Span<uint8_t> valueData)
    {
        if (data.GetLength() != valueData.GetLength())
        {
            return ReturnCode::InvalidLength;
        }

        return data.CopyTo(valueData);
    }

    ReturnCode Notify(TValue value, void* connection, UpdateMode mode = UpdateMode::Throttled)
    {
        auto data = Codec::Encode(value);
        return BluetoothLECharacteristicBase::Notify(MemoryMarshal::AsConstBytes(data), connection, mode);
    }

    [[deprecated("Pass UpdateMode::Force in place of true, or nothing in place of false.")]]
    ReturnCode Notify(TValue value, void* connection, bool force)
    {
        return Notify(value, connection, force ? UpdateMode::Force : UpdateMode::Throttled);
    }

    static ReturnCode Convert(Span<const uint8_t> data, TValue& value)
    {
        TData encoded = {};
        auto rc = CopyExact(data, MemoryMarshal::AsBytes(encoded));
        CHECK_RETURN_CODE(rc);

        Nullable<TValue> decoded = Codec::Decode(encoded);
        return decoded.TryGetValue(value) ? ReturnCode::Success : ReturnCode::InvalidData;
    }

    static ReturnCode ConvertBack(TValue value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto encoded = Codec::Encode(value);
        return BluetoothLECharacteristicBase::ReadData(MemoryMarshal::AsConstBytes(encoded), data, read, offset);
    }
};

template<typename TValue>
class BluetoothLECharacteristic : public BluetoothLEValueCharacteristic<TValue>
{
public:
    BluetoothLECharacteristic(bt_uuid_128& uuid, TValue updateThreshold, TValue initialValue, 
        TimeSpan updateCooldown = BluetoothLECharacteristicBase::DefaultUpdateCooldown) :
        BluetoothLEValueCharacteristic<TValue>(uuid, updateCooldown), _updateThreshold(updateThreshold),
        _value(initialValue), _sent(initialValue)
    {
    }

    // A change within the cooldown, or that the stack refuses, is sent once it can be, unless there's a newer one by
    // then.
    ReturnCode Update(TValue value, void* originator = nullptr, UpdateMode mode = UpdateMode::Throttled)
    {
        auto rc = SetValue(value);
        CHECK_RETURN_CODE(rc);

        if (mode != UpdateMode::Force && this->IsDelivered() && IsNear(value, _sent))
        {
            return ReturnCode::Success;
        }

        return Send(value, originator, mode);
    }

    ReturnCode Update(TValue value, UpdateMode mode)
    {
        return Update(value, nullptr, mode);
    }

    [[deprecated("Pass UpdateMode::Force in place of true, or nothing in place of false.")]]
    ReturnCode Update(TValue value, void* originator, bool force)
    {
        return Update(value, originator, force ? UpdateMode::Force : UpdateMode::Throttled);
    }

protected:
    ReturnCode Send(TValue value, void* originator, UpdateMode mode) override
    {
        auto rc = BluetoothLEValueCharacteristic<TValue>::Notify(value, originator, mode);
        CHECK_RETURN_CODE(rc);

        if (this->IsDelivered())
        {
            _sent = value;
        }

        return ReturnCode::Success;
    }

    // Clients read it, and it's sent again, on other threads than the one that updates it.
    ReturnCode GetValue(Nullable<TValue>& value) override
    {
        CriticalSection criticalSection;
        value = _value;
        return ReturnCode::Success;
    }

    ReturnCode SetValue(TValue value) override
    {
        CriticalSection criticalSection;
        _value = value;
        return ReturnCode::Success;
    }

private:
    TValue _updateThreshold;
    Nullable<TValue> _value;

    // Apart from the value, which a client can read before it's sent.
    TValue _sent;

    constexpr bool IsNear(TValue first, TValue second) const
    {
        if constexpr(std::is_same_v<TValue, bool> || !requires { first + second; })
        {
            return first == second;
        }
        else
        {
            return first == second || (first < second + _updateThreshold && second < first + _updateThreshold);
        }
    }
};

template<typename TValue>
class BluetoothLESettingCharacteristic : public BluetoothLEValueCharacteristic<TValue>
{
public:
    typedef TValue (*SettingGetter)();
    typedef ReturnCode (*SettingSetter)(TValue);

    BluetoothLESettingCharacteristic(bt_uuid_128& uuid,
        SettingGetter getter, SettingSetter setter = nullptr, 
        TimeSpan updateCooldown = BluetoothLECharacteristicBase::DefaultUpdateCooldown) : 
            BluetoothLEValueCharacteristic<TValue>(uuid, updateCooldown), _getter(getter), _setter(setter)
    {
    }

    // For a Setting<TValue>. What a client writes is saved, limited to the setting's range.
    template<typename TSetting>
        requires requires(TSetting& setting, TValue value)
        {
            { setting.Get() } -> std::same_as<TValue>;
            { setting.Set(value) } -> std::same_as<ReturnCode>;
        }
    BluetoothLESettingCharacteristic(bt_uuid_128& uuid, TSetting& setting,
        TimeSpan updateCooldown = BluetoothLECharacteristicBase::DefaultUpdateCooldown) :
            BluetoothLEValueCharacteristic<TValue>(uuid, updateCooldown), _setting(&setting),
            _getSetting([](void* source) { return static_cast<TSetting*>(source)->Get(); }),
            _setSetting([](void* target, TValue value) { return static_cast<TSetting*>(target)->Set(value); })
    {
    }

    ReturnCode TriggerUpdate(void* connection = nullptr)
    {
        return BluetoothLEValueCharacteristic<TValue>::Notify(Get(), connection);
    }

protected:
    ReturnCode GetValue(Nullable<TValue>& value) override
    {
        value = Get();
        return ReturnCode::Success;
    }

    ReturnCode SetValue(TValue value) override
    {
        if(_setting != nullptr)
        {
            return _setSetting(_setting, value);
        }

        return _setter != nullptr ? _setter(value) : ReturnCode::NotSupported;
    }

private:
    SettingGetter _getter = nullptr;
    SettingSetter _setter = nullptr;

    // Its type is known only to the constructor, so that an app without settings doesn't need storage for them.
    void* _setting = nullptr;
    TValue (*_getSetting)(void* source) = nullptr;
    ReturnCode (*_setSetting)(void* target, TValue value) = nullptr;

    TValue Get() const
    {
        return _setting != nullptr ? _getSetting(_setting) : _getter();
    }
};


class BluetoothLENameCharacteristic : public BluetoothLECharacteristicBase
{
public:
    BluetoothLENameCharacteristic(bt_uuid_128& uuid) : 
        BluetoothLECharacteristicBase(uuid)
    {
    }

    ReturnCode TriggerUpdate(void* connection = nullptr)
    {
        auto name = String::FromNullTerminated(bt_get_name());
        auto data = name.AsConstBytes();
        return BluetoothLECharacteristicBase::Notify(data, connection);
    }

    ReturnCode Write(Span<const uint8_t> data, const bt_conn* connection) override
    {
        Array<char, CONFIG_BT_DEVICE_NAME_MAX + 1> nameData;
        
        if(data.GetLength() > CONFIG_BT_DEVICE_NAME_MAX)
        {
            return ReturnCode::InvalidLength;
        }
        
        auto span = nameData.AsBytes();
        auto rc = data.CopyTo(span);
        CHECK_RETURN_CODE(rc);

                rc = SetName(nameData);
                CHECK_RETURN_CODE(rc);

                return TriggerUpdate((void*) connection);
    }

    ReturnCode Read(Span<uint8_t> data, uint32_t& read, uint16_t offset) override
    {
        auto name = String::FromNullTerminated(bt_get_name());
	    auto nameSpan = name.AsConstBytes();
	    return ReadData(nameSpan, data, read, offset);
    }

protected:
    ReturnCode Resend(void* originator) override
    {
        return TriggerUpdate(originator);
    }

private:
    ReturnCode SetName(StringLiteral name)
    {
        auto err = bt_set_name(name.GetData());
        return ErrorConverter::Convert(err);
    }
};

}
