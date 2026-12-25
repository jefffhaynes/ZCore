#pragma once

#include <concepts>
#include <type_traits>
#include "SettingBase.h"
#include <Range.h>
#include <Nullable.h>
#include "CoreString.h"
#include "Crc.h"
#include "CriticalSection.h"
#include "MemoryMarshal.h"
#include "SpanReader.h"
#include "SpanWriter.h"
#include "UnitHelper.h"

// A persisted value. An optional Range is enforced at every boundary the value
// can cross: Set() clamps before persisting (so a bad write can never be stored)
// and Sanitize() clamps what was loaded from storage (so a stale or corrupt
// stored value can never reach the code that applies it). Keep the range in
// sync with whatever consumes the setting, ideally by sharing one constant.

template <typename T, bool UnitLike = IsUnit<T>>
class Setting;

template <typename T>
class Setting<T, false> : public SettingBase
{
public:
    constexpr Setting(StringLiteral key, T defaultValue, bool throttle = false) : SettingBase(key, throttle),
        _value(defaultValue), _defaultValue(defaultValue)
    {
    }

    constexpr Setting(StringLiteral key, T defaultValue, Range<T> range, bool throttle = false) : SettingBase(key, throttle),
        _value(defaultValue), _defaultValue(defaultValue), _range(range)
    {
    }

    constexpr T Get() const
    {
        return _value;
    }

    constexpr ReturnCode Set(T value)
    {
        value = Constrain(value);
        auto data = MemoryMarshal::AsConstBytes(value);
        auto rc = SettingBase::Save(data);
        CHECK_RETURN_CODE(rc);

        _value = value;

        return ReturnCode::Success;
    }

    constexpr ReturnCode Reset() override
    {
        auto rc = SettingBase::Clear();
        CHECK_RETURN_CODE(rc);

        _value = _defaultValue;

        return ReturnCode::Success;
    }

protected:
    uint32_t GetValueLength() override
    {
        return sizeof(T);
    }

    void* GetValuePointer() override
    {
        return &_value;
    }

    void Sanitize() override
    {
        _value = Constrain(_value);
    }

private:
    T _value;
    T _defaultValue;
    Nullable<Range<T>> _range;

    constexpr T Constrain(T value) const
    {
        return _range.HasValue() ? _range.GetValue().Clamp(value) : value;
    }
};


// specialization for Unit types

template <typename T>
class Setting<T, true> : public SettingBase
{
public:
    constexpr Setting(StringLiteral key, T defaultValue, bool throttle = false) : SettingBase(key, throttle),
        _value(defaultValue), _defaultValue(defaultValue)
    {
    }

    constexpr Setting(StringLiteral key, T defaultValue, Range<T> range, bool throttle = false) : SettingBase(key, throttle),
        _value(defaultValue), _defaultValue(defaultValue), _range(range)
    {
    }

    constexpr T Get() const
    {
        return _value;
    }

    constexpr ReturnCode Set(T value)
    {
        value = Constrain(value);
        auto rawValue = UnitHelper::ToRawValue(value);
        auto data = MemoryMarshal::AsConstBytes(rawValue);
        auto rc = SettingBase::Save(data);
        CHECK_RETURN_CODE(rc);

        _value = value;

        return ReturnCode::Success;
    }

    constexpr ReturnCode Reset() override
    {
        auto rc = SettingBase::Clear();
        CHECK_RETURN_CODE(rc);

        _value = _defaultValue;

        return ReturnCode::Success;
    }

protected:
    uint32_t GetValueLength() override
    {
        return sizeof(T);
    }

    void* GetValuePointer() override
    {
        return &_value;
    }

    void Sanitize() override
    {
        _value = Constrain(_value);
    }

private:
    T _value;
    T _defaultValue;
    Nullable<Range<T>> _range;

    constexpr T Constrain(T value) const
    {
        return _range.HasValue() ? _range.GetValue().Clamp(value) : value;
    }
};


// A struct or Array saved as one record, so a power cut can't leave only some of its values saved.
// It's stored as it is in memory: it can't hold pointers, and changing its layout needs a new key.
// Its CRC-32 follows it, as storage can hand back a record that a power cut damaged. Such values
// aren't loaded.
template <typename T>
    requires(std::is_class_v<T>)
class Setting<T, false> : public SettingBase
{
    static_assert(std::is_trivially_copyable_v<T>, "A setting is saved byte for byte, so its type has to be one that "
        "can be copied that way: a struct of numbers, enums, units and Arrays of them.");

    static constexpr uint32_t StoredLength = sizeof(T) + sizeof(uint32_t);

    static_assert(StoredLength <= MaxValueLength, "The values are too long to be saved as one setting. "
        "With their CRC-32 they can be SettingBase::MaxValueLength bytes.");

public:
    typedef T (*Constrainer)(T values);

    // Only a bool, as a function of the wrong type would convert to one.
    template <std::same_as<bool> TThrottle = bool>
    constexpr Setting(StringLiteral key, T defaultValue, TThrottle throttle = false) :
        Setting(key, defaultValue, nullptr, throttle)
    {
    }

    constexpr Setting(StringLiteral key, T defaultValue, Constrainer constrain, bool throttle = false) :
        SettingBase(key, throttle), _value(defaultValue), _defaultValue(defaultValue), _constrain(constrain)
    {
    }

    T Get() const
    {
        CriticalSection section;

        return _value;
    }

    ReturnCode Set(T value)
    {
        value = Constrain(value);

        // Stray bytes in the padding would make storage write values that haven't changed.
#if __has_builtin(__builtin_clear_padding)
        __builtin_clear_padding(&value);
#endif

        auto values = MemoryMarshal::AsConstBytesUnsafe(value);
        Array<uint8_t, StoredLength> stored;
        SpanWriter<uint8_t> writer(stored);

        auto rc = writer.Write(values);
        CHECK_RETURN_CODE(rc);

        rc = writer.Write(Crc32<>::Calculate(values));
        CHECK_RETURN_CODE(rc);

        rc = SettingBase::Save(stored.AsSpan());
        CHECK_RETURN_CODE(rc);

        Assign(value);

        return ReturnCode::Success;
    }

    ReturnCode Reset() override
    {
        auto rc = SettingBase::Clear();
        CHECK_RETURN_CODE(rc);

        Assign(_defaultValue);

        return ReturnCode::Success;
    }

protected:
    uint32_t GetValueLength() override
    {
        return StoredLength;
    }

    // Nothing is read straight into the values: TakeLoaded checks them first.
    void* GetValuePointer() override
    {
        return nullptr;
    }

    ReturnCode TakeLoaded(Span<const uint8_t> loaded) override
    {
        SpanReader<const uint8_t> reader(loaded);
        auto values = reader.ReadSpan(sizeof(T));
        uint32_t crc = 0;

        auto rc = reader.Read(crc);
        CHECK_RETURN_CODE(rc);

        if(crc != Crc32<>::Calculate(values))
        {
            return ReturnCode::InvalidData;
        }

        auto value = _defaultValue;
        rc = values.CopyTo(MemoryMarshal::AsBytesUnsafe(value));
        CHECK_RETURN_CODE(rc);

        Assign(Constrain(value));

        return ReturnCode::Success;
    }

private:
    T _value;
    T _defaultValue;
    Constrainer _constrain;

    T Constrain(T value) const
    {
        return _constrain != nullptr ? _constrain(value) : value;
    }

    void Assign(const T& value)
    {
        CriticalSection section;

        _value = value;
    }
};
