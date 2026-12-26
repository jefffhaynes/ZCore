#pragma once

#include "TemperatureDelta.h"
#include "Unit.h"

namespace ZCore
{

class Temperature final : public Unit<Temperature, false>
{
public:
    using Unit<Temperature, false>::Unit;
    using Unit<Temperature, false>::operator*;
    using Unit<Temperature, false>::operator/;
    using Unit<Temperature, false>::operator+;
    using Unit<Temperature, false>::operator+=;

    friend struct Unit<Temperature, false>;
    friend constexpr Temperature operator*(ValueType, const Temperature&);

    static constexpr Temperature FromKelvin(ValueType kelvin) { return Temperature(kelvin); }
    static constexpr Temperature FromCelsius(ValueType celsius) { return Temperature(celsius + CelsiusOffset); }
    static constexpr Temperature FromFahrenheit(ValueType fahrenheit)
    {
        // convert fahrenheit to celsius first
        auto celsius = (fahrenheit - FahrenheitOffset) * FahrenheitToCelsiusFactor;
        return FromCelsius(celsius);
    }

    constexpr ValueType ToKelvin() const { return ToUnits(); }
    constexpr ValueType ToCelsius() const { return ToUnits() - CelsiusOffset; }
    constexpr ValueType ToFahrenheit() const 
    { 
        auto celsius = ToCelsius();
        return celsius * CelsiusToFahrenheitFactor + FahrenheitOffset;
    }

    constexpr TemperatureDelta operator-(const Temperature& other) const
    {
        return TemperatureDelta::FromKelvin(ToKelvin() - other.ToKelvin());
    }

    constexpr Temperature operator+(const TemperatureDelta& delta) const { return Temperature(ToKelvin() + delta.ToKelvin()); }
    constexpr Temperature operator-(const TemperatureDelta& delta) const { return Temperature(ToKelvin() - delta.ToKelvin()); }
    constexpr Temperature& operator+=(const TemperatureDelta& delta) { return *this = *this + delta; }
    constexpr Temperature& operator-=(const TemperatureDelta& delta) { return *this = *this - delta; }

    friend constexpr Temperature operator+(const TemperatureDelta& delta, const Temperature& temperature)
    {
        return temperature + delta;
    }

private:
    static constexpr ValueType CelsiusOffset = 273.15;
    static constexpr ValueType FahrenheitOffset = 32.0;
    static constexpr ValueType FahrenheitToCelsiusFactor = 5.0 / 9.0;
    static constexpr ValueType CelsiusToFahrenheitFactor = 9.0 / 5.0;
};

}

#include "UnitOperators.h"
