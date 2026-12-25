#pragma once

#include <ICrc.h>
#include <Array.h>
#include <concepts>
#include <limits>

// A CRC of any whole number of bytes. Its parameters are as the usual catalogs list them
// (https://reveng.sourceforge.io/crc-catalogue/), the polynomial and initial value unreflected even where
// Reflected is set. Reflected is the catalogs' "refin" and "refout", which this takes to be the same: data
// goes in least significant bit first, and the CRC comes out that way too.
//
// Each set of parameters that's used has a table of 256 Ts, 1 KB for a CRC-32.
template<std::unsigned_integral T, T Polynomial, T InitialValue = 0, bool Reflected = false, T FinalXor = 0>
class Crc : public ICrc
{
    static_assert(std::numeric_limits<T>::digits >= 8, "A CRC is of whole bytes");

public:
    constexpr Crc()
    {
        Reset();
    }

    constexpr ~Crc() override = default;

    constexpr void Reset() override
    {
        _register = InitialRegister;
    }

    constexpr void Update(uint8_t data) override
    {
        _register = Step(_register, data);
    }

    constexpr void Update(Span<const uint8_t> data) override
    {
        _register = Step(_register, data);
    }

    constexpr T GetValue() const
    {
        return _register ^ FinalXor;
    }

    // Carries on from `crc`, the CRC of what came before `data`.
    static constexpr T UpdateValue(T crc, uint8_t data)
    {
        return Step(crc ^ FinalXor, data) ^ FinalXor;
    }

    // The CRC of `data`, carrying on from `crc`, the CRC of what came before it, if anything did.
    static constexpr T Calculate(Span<const uint8_t> data, T crc = EmptyValue)
    {
        return Step(crc ^ FinalXor, data) ^ FinalXor;
    }

private:
    static constexpr int Width = std::numeric_limits<T>::digits;

    static constexpr T ReverseBits(T value)
    {
        T reversed = 0;

        for(int i = 0; i < Width; i++)
        {
            reversed = static_cast<T>((reversed << 1) | ((value >> i) & 1));
        }

        return reversed;
    }

    // A reflected CRC is worked out with everything reversed, rather than reversing each byte.
    static constexpr T InitialRegister = Reflected ? ReverseBits(InitialValue) : InitialValue;

    // The CRC of no data.
    static constexpr T EmptyValue = InitialRegister ^ FinalXor;

    static constexpr Array<T, 256> Table = []()
    {
        constexpr T TopBit = static_cast<T>(T{1} << (Width - 1));
        constexpr T ReversedPolynomial = ReverseBits(Polynomial);

        Array<T, 256> table;
        T index = 0;

        for(auto& entry : table)
        {
            entry = Reflected ? index : static_cast<T>(index << (Width - 8));

            for(int i = 0; i < 8; i++)
            {
                if constexpr(Reflected)
                {
                    entry = static_cast<T>((entry >> 1) ^ ((entry & 1) ? ReversedPolynomial : 0));
                }
                else
                {
                    entry = static_cast<T>((entry << 1) ^ ((entry & TopBit) ? Polynomial : 0));
                }
            }

            index++;
        }

        return table;
    }();

    T _register;

    static constexpr T Step(T value, uint8_t data)
    {
        T entry = 0;

        if constexpr(Reflected)
        {
            Table.TryGet(static_cast<uint8_t>(value ^ data), entry);
            return static_cast<T>((value >> 8) ^ entry);
        }
        else
        {
            Table.TryGet(static_cast<uint8_t>((value >> (Width - 8)) ^ data), entry);
            return static_cast<T>((value << 8) ^ entry);
        }
    }

    static constexpr T Step(T value, Span<const uint8_t> data)
    {
        for(auto b : data)
        {
            value = Step(value, b);
        }

        return value;
    }
};

// CRC-8/SMBUS, unless told otherwise.
template<uint8_t Polynomial = 0x07, uint8_t InitialValue = 0, bool Reflected = false, uint8_t FinalXor = 0>
class Crc8 : public Crc<uint8_t, Polynomial, InitialValue, Reflected, FinalXor>
{
public:
    constexpr Crc8() : Crc<uint8_t, Polynomial, InitialValue, Reflected, FinalXor>()
    {
    }

    constexpr ~Crc8() override = default;
};

// CRC-16/IBM-3740, often called CCITT-FALSE, unless told otherwise. Modbus's is
// Crc16<0x8005, 0xFFFF, true>.
template<uint16_t Polynomial = 0x1021, uint16_t InitialValue = 0xFFFF, bool Reflected = false, uint16_t FinalXor = 0>
class Crc16 : public Crc<uint16_t, Polynomial, InitialValue, Reflected, FinalXor>
{
public:
    constexpr Crc16() : Crc<uint16_t, Polynomial, InitialValue, Reflected, FinalXor>()
    {
    }

    constexpr ~Crc16() override = default;
};

// CRC-32/ISO-HDLC, unless told otherwise: the CRC-32 of zlib, PNG and Ethernet. CRC-32C is
// Crc32<0x1EDC6F41>.
template<uint32_t Polynomial = 0x04C11DB7, uint32_t InitialValue = 0xFFFFFFFF, bool Reflected = true,
    uint32_t FinalXor = 0xFFFFFFFF>
class Crc32 : public Crc<uint32_t, Polynomial, InitialValue, Reflected, FinalXor>
{
public:
    constexpr Crc32() : Crc<uint32_t, Polynomial, InitialValue, Reflected, FinalXor>()
    {
    }

    constexpr ~Crc32() override = default;
};
