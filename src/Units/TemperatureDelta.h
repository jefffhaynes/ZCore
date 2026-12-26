#pragma once

#include "Unit.h"

namespace ZCore
{

// How far apart two temperatures are: 10 K, 10 °C and 18 °F are the same.
class TemperatureDelta final : public Unit<TemperatureDelta>
{
public:
    using Unit<TemperatureDelta>::Unit;
    using Unit<TemperatureDelta>::operator*;
    using Unit<TemperatureDelta>::operator/;

    friend class Unit<TemperatureDelta>;
    friend constexpr TemperatureDelta operator*(ValueType, const TemperatureDelta&);

    static constexpr TemperatureDelta FromKelvin(ValueType kelvin) { return TemperatureDelta(kelvin); }
    static constexpr TemperatureDelta FromCelsius(ValueType celsius) { return TemperatureDelta(celsius); }
    static constexpr TemperatureDelta FromFahrenheit(ValueType fahrenheit)
    {
        return TemperatureDelta(fahrenheit / FahrenheitPerKelvin);
    }

    constexpr ValueType ToKelvin() const { return ToUnits(); }
    constexpr ValueType ToCelsius() const { return ToUnits(); }
    constexpr ValueType ToFahrenheit() const { return ToUnits() * FahrenheitPerKelvin; }

private:
    static constexpr ValueType FahrenheitPerKelvin = 1.8;
};

}
