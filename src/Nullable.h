#pragma once

#include <cassert>
#include <concepts>
#include <type_traits>

namespace ZCore
{

template<typename T>
class Nullable
{
public:
    constexpr Nullable() : _hasValue(false), _value{}
    {
    }

    constexpr Nullable(T value) : _hasValue(true), _value(value)
    {
    }

    // Not for a scalar's own type, so that `= {}` clears it as it does any other.
    template<typename U = T>
        requires (std::convertible_to<U, T> && !(std::is_scalar_v<T> && std::same_as<std::remove_cvref_t<U>, T>))
    constexpr Nullable& operator=(U&& value)
    {
        _value = static_cast<T>(value);
        _hasValue = true;
        return *this;
    }

    constexpr bool operator==(T value) const
    {
        if(!_hasValue)
        {
            return false;
        }

        return _value == value;
    }

    constexpr bool operator!=(T value) const
    {
        if(!_hasValue)
        {
            return true;
        }

        return _value != value;
    }

    constexpr bool HasValue() const
    {
        return _hasValue;
    }

    constexpr T& GetValue()
    {
        assert(_hasValue);
        return _value;
    }

    constexpr const T& GetValue() const
    {
        assert(_hasValue);
        return _value;
    }

    constexpr bool TryGetValue(T& value) const
    {
        if(!_hasValue)
        {
            return false;
        }

        value = _value;

        return true;
    }

    constexpr T GetValueOrDefault() const
    {
        return _hasValue ? _value : T();
    }

    constexpr void Clear()
    {
        _hasValue = false;
    }

private:
    bool _hasValue;
    T _value;
};

}
