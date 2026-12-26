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

namespace ZCore
{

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
    constexpr Setting(StringLiteral key, T defaultValue, SaveMode saveMode = SaveMode::Immediate) :
        SettingBase(key, saveMode), _value(defaultValue), _defaultValue(defaultValue)
    {
    }

    constexpr Setting(StringLiteral key, T defaultValue, Range<T> range, SaveMode saveMode = SaveMode::Immediate) :
        SettingBase(key, saveMode), _value(defaultValue), _defaultValue(defaultValue), _range(range)
    {
    }

    // GCC warns within a deprecated constexpr constructor as well as where it's called.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    [[deprecated("Pass SaveMode::Throttled in place of true, or nothing in place of false.")]]
    constexpr Setting(StringLiteral key, T defaultValue, bool throttle) :
        Setting(key, defaultValue, ToSaveMode(throttle))
    {
    }

    [[deprecated("Pass SaveMode::Throttled in place of true, or nothing in place of false.")]]
    constexpr Setting(StringLiteral key, T defaultValue, Range<T> range, bool throttle) :
        Setting(key, defaultValue, range, ToSaveMode(throttle))
    {
    }
#pragma GCC diagnostic pop

    // An 8-byte value could otherwise be read half changed.
    T Get() const
    {
        CriticalSection section;

        return _value;
    }

    ReturnCode Set(T value)
    {
        value = Constrain(value);
        auto data = MemoryMarshal::AsConstBytes(value);

        return SettingBase::Save(data, [&] { _value = value; });
    }

    ReturnCode Reset() override
    {
        return SettingBase::Clear([this] { _value = _defaultValue; });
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
    constexpr Setting(StringLiteral key, T defaultValue, SaveMode saveMode = SaveMode::Immediate) :
        SettingBase(key, saveMode), _value(defaultValue), _defaultValue(defaultValue)
    {
    }

    constexpr Setting(StringLiteral key, T defaultValue, Range<T> range, SaveMode saveMode = SaveMode::Immediate) :
        SettingBase(key, saveMode), _value(defaultValue), _defaultValue(defaultValue), _range(range)
    {
    }

    // GCC warns within a deprecated constexpr constructor as well as where it's called.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    [[deprecated("Pass SaveMode::Throttled in place of true, or nothing in place of false.")]]
    constexpr Setting(StringLiteral key, T defaultValue, bool throttle) :
        Setting(key, defaultValue, ToSaveMode(throttle))
    {
    }

    [[deprecated("Pass SaveMode::Throttled in place of true, or nothing in place of false.")]]
    constexpr Setting(StringLiteral key, T defaultValue, Range<T> range, bool throttle) :
        Setting(key, defaultValue, range, ToSaveMode(throttle))
    {
    }
#pragma GCC diagnostic pop

    // An 8-byte value could otherwise be read half changed.
    T Get() const
    {
        CriticalSection section;

        return _value;
    }

    ReturnCode Set(T value)
    {
        value = Constrain(value);
        auto rawValue = UnitHelper::ToRawValue(value);
        auto data = MemoryMarshal::AsConstBytes(rawValue);

        return SettingBase::Save(data, [&] { _value = value; });
    }

    ReturnCode Reset() override
    {
        return SettingBase::Clear([this] { _value = _defaultValue; });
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
// It's stored as it is in memory, so it can't hold pointers, and changing its layout needs a new key.
// A CRC-32 follows it, as storage can hand back a record that a power cut damaged.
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

    constexpr Setting(StringLiteral key, T defaultValue, SaveMode saveMode = SaveMode::Immediate) :
        Setting(key, defaultValue, nullptr, saveMode)
    {
    }

    constexpr Setting(StringLiteral key, T defaultValue, Constrainer constrain, SaveMode saveMode = SaveMode::Immediate) :
        SettingBase(key, saveMode), _value(defaultValue), _defaultValue(defaultValue), _constrain(constrain)
    {
    }

    // GCC warns within a deprecated constexpr constructor as well as where it's called.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    // Only a bool, as a function of the wrong type would convert to one.
    template <std::same_as<bool> TThrottle>
    [[deprecated("Pass SaveMode::Throttled in place of true, or nothing in place of false.")]]
    constexpr Setting(StringLiteral key, T defaultValue, TThrottle throttle) :
        Setting(key, defaultValue, nullptr, ToSaveMode(throttle))
    {
    }

    [[deprecated("Pass SaveMode::Throttled in place of true, or nothing in place of false.")]]
    constexpr Setting(StringLiteral key, T defaultValue, Constrainer constrain, bool throttle) :
        Setting(key, defaultValue, constrain, ToSaveMode(throttle))
    {
    }
#pragma GCC diagnostic pop

    T Get() const
    {
        CriticalSection section;

        return _value;
    }

    ReturnCode Set(T value)
    {
        value = Constrain(value);
        Array<uint8_t, StoredLength> stored;

        auto rc = WriteStored(value, stored);
        CHECK_RETURN_CODE(rc);

        return SettingBase::Save(stored.AsSpan(), [&] { _value = value; });
    }

    ReturnCode Reset() override
    {
        return SettingBase::Clear([this] { _value = _defaultValue; });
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

    int LoadValue(settings_read_cb read, void* argument) override
    {
        Array<uint8_t, StoredLength> buffer;
        return LoadThrough(buffer, read, argument);
    }

    ReturnCode SaveValue() override
    {
        Array<uint8_t, StoredLength> buffer;
        return SaveThrough(buffer);
    }

    ReturnCode CopyValue(Span<uint8_t> destination) override
    {
        return WriteStored(Get(), destination);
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

        value = Constrain(value);

        CriticalSection section;
        _value = value;

        return ReturnCode::Success;
    }

private:
    T _value;
    T _defaultValue;
    Constrainer _constrain;

    static ReturnCode WriteStored(T value, Span<uint8_t> destination)
    {
        // Stray bytes in the padding would make storage write values that haven't changed.
#if __has_builtin(__builtin_clear_padding)
        __builtin_clear_padding(&value);
#endif

        auto values = MemoryMarshal::AsConstBytesUnsafe(value);
        SpanWriter<uint8_t> writer(destination);

        auto rc = writer.Write(values);
        CHECK_RETURN_CODE(rc);

        return writer.Write(Crc32<>::Calculate(values));
    }

    T Constrain(T value) const
    {
        return _constrain != nullptr ? _constrain(value) : value;
    }
};

}
