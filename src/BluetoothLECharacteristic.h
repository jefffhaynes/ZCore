#pragma once

#include "ReturnCode.h"
#include "MemoryMarshal.h"
#include "Clock.h"
#include "CriticalSection.h"
#include "CoreString.h"
#include "EventHandler.h"
#include "BluetoothLEConnections.h"
#include "Temperature.h"
#include "Power.h"
#include "Illuminance.h"
#include "SignalStrength.h"
#include "Angle.h"
#include "Nullable.h"
#include "Timer.h"

// The app's own, if it has one.
#if __has_include("ImageManager.h")
#include "ImageManager.h"
#endif

#include <algorithm>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/gatt.h>

class BluetoothLECharacteristicBase
{
public:
    typedef bt_gatt_attr* (*FindAttributeCallback)(const bt_uuid_128& uuid);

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

    static void SetFindAttributeCallback(FindAttributeCallback callback)
    {
        _findAttributeCallback = callback;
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

    ReturnCode Notify(Span<const uint8_t> data, void* originator, bool force = false)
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

        if (IsUpdatingFirmware())
        {
            return HasSubscriber() ? ResendAfter(FirmwareUpdateRetry, originator) : ReturnCode::Success;
        }

        auto cooldown = _lastUpdate + _updateCooldown - Clock::GetUptime();

        if(!force && cooldown > TimeSpan::Zero())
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

private:
    static constexpr TimeSpan FirmwareUpdateRetry = TimeSpan::FromSeconds(1);

    static FindAttributeCallback _findAttributeCallback;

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

    static bool IsUpdatingFirmware()
    {
#if __has_include("ImageManager.h")
        return ImageManager::IsUpdating();
#else
        return false;
#endif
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

template<typename TValue>
class BluetoothLEValueCharacteristic : public BluetoothLECharacteristicBase
{
    typedef float TTemperature;
    typedef float TPower;
    typedef float TIlluminance;
    typedef float TSignalStrength;
    typedef float TAngle;
    typedef uint32_t TTime;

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
            rc = Send(latest, (void*) connection, false);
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

    virtual ReturnCode Send(TValue value, void* originator, bool force)
    {
        return Notify(value, originator, force);
    }

    ReturnCode Resend(void* originator) override
    {
        Nullable<TValue> value;
        auto rc = GetValue(value);
        CHECK_RETURN_CODE(rc);

        return value.HasValue() ? Send(value.GetValue(), originator, true) : ReturnCode::Success;
    }

    static constexpr ReturnCode CopyExact(Span<const uint8_t> data, Span<uint8_t> valueData)
    {
        if (data.GetLength() != valueData.GetLength())
        {
            return ReturnCode::InvalidLength;
        }

        return data.CopyTo(valueData);
    }


    ReturnCode Notify(float value, void* connection, bool force = false)
    {
        auto data = MemoryMarshal::AsConstBytes(value);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    ReturnCode Notify(bool value, void* connection, bool force = false)
    {
        auto data = MemoryMarshal::AsConstBytes(value);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    ReturnCode Notify(uint32_t value, void* connection, bool force = false)
    {
        auto data = MemoryMarshal::AsConstBytes(value);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    ReturnCode Notify(Power value, void* connection, bool force = false)
    {
        auto watts = (TPower) value.ToWatts();
        auto data = MemoryMarshal::AsConstBytes(watts);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    ReturnCode Notify(TimeSpan value, void* connection, bool force = false)
    {
	    auto seconds = (TTime) value.ToSeconds();
        auto data = MemoryMarshal::AsConstBytes(seconds);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    ReturnCode Notify(Angle value, void* connection, bool force = false)
    {
        auto degrees = value.ToDegrees();
        auto data = MemoryMarshal::AsConstBytes(degrees);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    ReturnCode Notify(Temperature value, void* connection, bool force = false)
    {
        auto celcius = (TTemperature) value.ToCelsius();
        auto data = MemoryMarshal::AsConstBytes(celcius);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }
    
    ReturnCode Notify(SignalStrength value, void* connection, bool force = false)
    {
        auto db = (TSignalStrength) value.ToDecibels();
        auto data = MemoryMarshal::AsConstBytes(db);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    ReturnCode Notify(Illuminance value, void* connection, bool force = false)
    {
        auto lux = (TIlluminance) value.ToLux();
        auto data = MemoryMarshal::AsConstBytes(lux);
        return BluetoothLECharacteristicBase::Notify(data, connection, force);
    }

    static constexpr ReturnCode Convert(Span<const uint8_t> data, float& value)
    {
        auto valueData = MemoryMarshal::AsBytes(value);
        return CopyExact(data, valueData);
    }

    static constexpr ReturnCode Convert(Span<const uint8_t> data, uint32_t& value)
    {
        auto valueData = MemoryMarshal::AsBytes(value);
        return CopyExact(data, valueData);
    }
    
    static constexpr ReturnCode Convert(Span<const uint8_t> data, bool& value)
    {
        // Copied straight into a bool, a client's 0x02 would be neither true nor false.
        uint8_t byte = 0;
        auto valueData = MemoryMarshal::AsBytes(byte);
        auto rc = CopyExact(data, valueData);
        CHECK_RETURN_CODE(rc);

        value = byte != 0;

        return ReturnCode::Success;
    }

    static constexpr ReturnCode Convert(Span<const uint8_t> data, Power& value)
    {
        TPower watts = 0;
        auto valueData = MemoryMarshal::AsBytes(watts);
        auto rc = CopyExact(data, valueData);
        CHECK_RETURN_CODE(rc);

        value = Power::FromWatts(watts);

        return ReturnCode::Success;
    }

    static constexpr ReturnCode Convert(Span<const uint8_t> data, Illuminance& value)
    {
        TIlluminance lux = 0;
        auto valueData = MemoryMarshal::AsBytes(lux);
        auto rc = CopyExact(data, valueData);
        CHECK_RETURN_CODE(rc);

        value = Illuminance::FromLux(lux);

        return ReturnCode::Success;
    }

    static constexpr ReturnCode Convert(Span<const uint8_t> data, Temperature& value)
    {
        TTemperature celsius = 0;
        auto valueData = MemoryMarshal::AsBytes(celsius);
        auto rc = CopyExact(data, valueData);
        CHECK_RETURN_CODE(rc);

        value = Temperature::FromCelsius(celsius);

        return ReturnCode::Success;
    }
    
    static constexpr ReturnCode Convert(Span<const uint8_t> data, SignalStrength& value)
    {
        TSignalStrength db = 0;
        auto valueData = MemoryMarshal::AsBytes(db);
        auto rc = CopyExact(data, valueData);
        CHECK_RETURN_CODE(rc);

        value = SignalStrength::FromDecibels(db);

        return ReturnCode::Success;
    }

    static constexpr ReturnCode Convert(Span<const uint8_t> data, TimeSpan& value)
    {
        TTime seconds = 0;
        auto valueData = MemoryMarshal::AsBytes(seconds);
        auto rc = CopyExact(data, valueData);
        CHECK_RETURN_CODE(rc);

        value = TimeSpan::FromSeconds(seconds);

        return ReturnCode::Success;
    }

    static constexpr ReturnCode Convert(Span<const uint8_t> data, Angle& value)
    {
        TAngle degrees = 0;
        auto valueData = MemoryMarshal::AsBytes(degrees);
        auto rc = CopyExact(data, valueData);
        CHECK_RETURN_CODE(rc);

        value = Angle::FromDegrees(degrees);

        return ReturnCode::Success;
    }

    static ReturnCode ConvertBack(float value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto valueData = MemoryMarshal::AsConstBytes(value);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }

    static ReturnCode ConvertBack(uint32_t value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto valueData = MemoryMarshal::AsConstBytes(value);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }

    static ReturnCode ConvertBack(bool value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto valueData = MemoryMarshal::AsConstBytes(value);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }
    
    static ReturnCode ConvertBack(Temperature value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto celsius = (TTemperature) value.ToCelsius();
        auto valueData = MemoryMarshal::AsConstBytes(celsius);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }

    static ReturnCode ConvertBack(Power value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto watts = (TPower) value.ToWatts();
        auto valueData = MemoryMarshal::AsConstBytes(watts);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }
    
    static ReturnCode ConvertBack(SignalStrength value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto db = (TSignalStrength) value.ToDecibels();
        auto valueData = MemoryMarshal::AsConstBytes(db);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }

    static ReturnCode ConvertBack(Illuminance value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto lux = (TIlluminance) value.ToLux();
        auto valueData = MemoryMarshal::AsConstBytes(lux);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }
    
    static ReturnCode ConvertBack(TimeSpan value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto seconds = (TTime) value.ToSeconds();
        auto valueData = MemoryMarshal::AsConstBytes(seconds);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
    }
    
    static ReturnCode ConvertBack(Angle value, Span<uint8_t> data, uint32_t& read, uint16_t offset)
    {
        auto degrees = (TAngle) value.ToDegrees();
        auto valueData = MemoryMarshal::AsConstBytes(degrees);
        return BluetoothLECharacteristicBase::ReadData(valueData, data, read, offset);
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
    // then. `force` skips the cooldown, and sends an unchanged value too.
    ReturnCode Update(TValue value, void* originator = nullptr, bool force = false)
    {
        auto rc = SetValue(value);
        CHECK_RETURN_CODE(rc);

        if (!force && this->IsDelivered() && IsNear(value, _sent))
        {
            return ReturnCode::Success;
        }

        return Send(value, originator, force);
    }

protected:
    ReturnCode Send(TValue value, void* originator, bool force) override
    {
        auto rc = BluetoothLEValueCharacteristic<TValue>::Notify(value, originator, force);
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
        if constexpr(std::is_same_v<TValue, bool>)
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

    ReturnCode TriggerUpdate(void* connection = nullptr)
    {
        TValue value = _getter();
        return BluetoothLEValueCharacteristic<TValue>::Notify(value, connection);
    }

protected:
    ReturnCode GetValue(Nullable<TValue>& value) override
    {
        value = _getter();
        return ReturnCode::Success;
    }

    ReturnCode SetValue(TValue value) override
    {
        if(_setter == nullptr)
        {
            return ReturnCode::NotSupported;
        }

        return _setter(value);
    }

private:
    SettingGetter _getter;
    SettingSetter _setter;

    ReturnCode Notify(TValue value)
    {
        return BluetoothLEValueCharacteristic<TValue>::Notify(value, nullptr);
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