#pragma once

#include <concepts>
#include "BluetoothLECodec.h"

namespace ZCore
{

namespace BluetoothLECodecTests
{
    // Every kind of value goes out as the same number of bytes in every version, or an app on a phone would misread it.
    template<typename TValue, typename TData>
    concept SentAs = requires(TValue value, TData data)
    {
        { BluetoothLECodec<TValue>::Encode(value) } -> std::same_as<TData>;
        { BluetoothLECodec<TValue>::Decode(data) } -> std::same_as<TValue>;
    };

    static_assert(SentAs<bool, uint8_t>);
    static_assert(SentAs<float, float>);
    static_assert(SentAs<uint32_t, uint32_t>);
    static_assert(SentAs<uint16_t, uint16_t>);
    static_assert(SentAs<Angle, float>);
    static_assert(SentAs<Illuminance, float>);
    static_assert(SentAs<Power, float>);
    static_assert(SentAs<SignalStrength, float>);
    static_assert(SentAs<Temperature, float>);
    static_assert(SentAs<TimeSpan, uint32_t>);

    static_assert(BluetoothLECodec<bool>::Encode(true) == 1);
    static_assert(BluetoothLECodec<bool>::Encode(false) == 0);
    static_assert(BluetoothLECodec<bool>::Decode(2));
    static_assert(!BluetoothLECodec<bool>::Decode(0));

    constexpr bool IsNear(float first, float second)
    {
        return first - second < 0.001F && second - first < 0.001F;
    }

    static_assert(IsNear(BluetoothLECodec<Angle>::Encode(Angle::FromDegrees(90)), 90));
    static_assert(IsNear(BluetoothLECodec<Angle>::Decode(180).ToRadians(), 3.14159F));
    static_assert(BluetoothLECodec<Illuminance>::Encode(Illuminance::FromLux(500)) == 500);
    static_assert(BluetoothLECodec<Illuminance>::Decode(500) == Illuminance::FromLux(500));
    static_assert(IsNear(BluetoothLECodec<Power>::Encode(Power::FromMilliwatts(1500)), 1.5F));
    static_assert(BluetoothLECodec<Power>::Decode(2) == Power::FromWatts(2));
    static_assert(BluetoothLECodec<SignalStrength>::Encode(SignalStrength::FromDecibels(-3)) == -3);
    static_assert(BluetoothLECodec<SignalStrength>::Decode(-3) == SignalStrength::FromDecibels(-3));
    static_assert(IsNear(BluetoothLECodec<Temperature>::Encode(Temperature::FromKelvin(300)), 26.85F));
    static_assert(IsNear(BluetoothLECodec<Temperature>::Decode(0).ToKelvin(), 273.15F));
    static_assert(BluetoothLECodec<TimeSpan>::Encode(TimeSpan::FromMilliseconds(2999)) == 2);
    static_assert(BluetoothLECodec<TimeSpan>::Decode(60) == TimeSpan::FromMinutes(1));
}

}
