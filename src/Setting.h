#pragma once

#include <concepts>
#include <type_traits>
#include "SettingBase.h"
#include <Range.h>
#include <Nullable.h>
#include "CoreString.h"
#include "CriticalSection.h"
#include "MemoryMarshal.h"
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


// Several values saved as one setting, for those that are only right together: a struct of numbers,
// enums and units, or an Array of them. They're one record in storage, so if the power goes while
// they're saved, all of them are as they were before or all of them are new.
//
//     struct Calibration
//     {
//         float Gain;
//         float Offset;
//     };
//
//     Setting<Calibration> calibration("app/calibration", { .Gain = 1, .Offset = 0 });
//
// Storage holds the struct as it is in memory. So it can't have pointers in it, or anything that has
// one, such as a Span. And once values were saved, a change to the struct needs a new key. If the change
// is to its size, the saved values aren't loaded. If it's only to their order, each is loaded as another.
//
// In place of a Range there can be a function that brings the values back into their ranges.
template <typename T>
    requires(std::is_class_v<T>)
class Setting<T, false> : public SettingBase
{
    static_assert(std::is_trivially_copyable_v<T>, "A setting is saved byte for byte, so its type has to be one that "
        "can be copied that way: a struct of numbers, enums, units and Arrays of them.");

    static_assert(sizeof(T) <= MaxValueLength, "The values are too long to be saved as one setting. "
        "SettingBase::MaxValueLength is the limit, in bytes.");

public:
    // Gives the values nearest to those it's given that can be used.
    typedef T (*Constrainer)(T values);

    // Takes only a bool for the throttle, as a function that isn't quite a Constrainer converts to one.
    template <std::same_as<bool> TThrottle = bool>
    constexpr Setting(StringLiteral key, T defaultValue, TThrottle throttle = false) :
        Setting(key, defaultValue, nullptr, throttle)
    {
    }

    constexpr Setting(StringLiteral key, T defaultValue, Constrainer constrain, bool throttle = false) :
        SettingBase(key, throttle), _value(defaultValue), _defaultValue(defaultValue), _constrain(constrain)
    {
    }

    // All the values as they were at one moment, even if another thread is setting them.
    T Get() const
    {
        CriticalSection section;

        return _value;
    }

    // Replaces all the values. Threads that each change some of them, by setting what they got with
    // a change, have to take turns.
    ReturnCode Set(T value)
    {
        value = Constrain(value);

        // The padding between the values is whatever was in memory. Left in, it would be saved too,
        // and storage would take the same values for different ones and write them again.
#if __has_builtin(__builtin_clear_padding)
        __builtin_clear_padding(&value);
#endif

        // Checked above to be a type whose bytes are all there is to it.
        auto rc = SettingBase::Save(MemoryMarshal::AsConstBytesUnsafe(value));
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
        return sizeof(T);
    }

    void* GetValuePointer() override
    {
        return &_value;
    }

    // The values are constrained before any thread can get them.
    ReturnCode TakeLoaded(Span<const uint8_t> loaded) override
    {
        auto value = _defaultValue;
        auto rc = loaded.CopyTo(MemoryMarshal::AsBytesUnsafe(value));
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
