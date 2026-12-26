#pragma once

#include <cstdint>
#include "Angle.h"
#include "Concepts.h"
#include "Illuminance.h"
#include "Power.h"
#include "SignalStrength.h"
#include "Temperature.h"
#include "TimeSpan.h"

namespace ZCore
{

// How a characteristic's value is sent: as the bytes of the number that Encode returns. An app can specialize it for
// a type of its own, whose Decode can return a Nullable, empty to refuse what a client wrote.
template<typename TValue>
struct BluetoothLECodec;

template<Arithmetic TValue>
struct BluetoothLECodec<TValue>
{
    static constexpr TValue Encode(TValue value) { return value; }
    static constexpr TValue Decode(TValue data) { return data; }
};

// A client can write any byte, but only 0 and 1 are a bool's.
template<>
struct BluetoothLECodec<bool>
{
    static constexpr uint8_t Encode(bool value) { return value ? 1 : 0; }
    static constexpr bool Decode(uint8_t data) { return data != 0; }
};

template<>
struct BluetoothLECodec<Angle>
{
    static constexpr float Encode(Angle value) { return static_cast<float>(value.ToDegrees()); }
    static constexpr Angle Decode(float degrees) { return Angle::FromDegrees(degrees); }
};

template<>
struct BluetoothLECodec<Illuminance>
{
    static constexpr float Encode(Illuminance value) { return static_cast<float>(value.ToLux()); }
    static constexpr Illuminance Decode(float lux) { return Illuminance::FromLux(lux); }
};

template<>
struct BluetoothLECodec<Power>
{
    static constexpr float Encode(Power value) { return static_cast<float>(value.ToWatts()); }
    static constexpr Power Decode(float watts) { return Power::FromWatts(watts); }
};

template<>
struct BluetoothLECodec<SignalStrength>
{
    static constexpr float Encode(SignalStrength value) { return static_cast<float>(value.ToDecibels()); }
    static constexpr SignalStrength Decode(float decibels) { return SignalStrength::FromDecibels(decibels); }
};

template<>
struct BluetoothLECodec<Temperature>
{
    static constexpr float Encode(Temperature value) { return static_cast<float>(value.ToCelsius()); }
    static constexpr Temperature Decode(float celsius) { return Temperature::FromCelsius(celsius); }
};

template<>
struct BluetoothLECodec<TimeSpan>
{
    static constexpr uint32_t Encode(TimeSpan value) { return static_cast<uint32_t>(value.ToSeconds()); }
    static constexpr TimeSpan Decode(uint32_t seconds) { return TimeSpan::FromSeconds(seconds); }
};

}
