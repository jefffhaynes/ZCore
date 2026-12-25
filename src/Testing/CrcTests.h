#pragma once

#include "Crc.h"

namespace CrcTests
{
    constexpr uint8_t testData[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };

    static_assert(Crc8<>::Calculate(Span<const uint8_t>()) == 0x00, "CRC8 default initial value failed");
    static_assert(Crc16<>::Calculate(Span<const uint8_t>()) == 0xFFFF, "CRC16 default initial value failed");

    static_assert(Crc8<>::Calculate(Span<const uint8_t>(testData)) == 0xF4, "CRC8 known vector failed");
    static_assert(Crc16<>::Calculate(Span<const uint8_t>(testData)) == 0x29B1, "CRC16 known vector failed");

    static_assert([]{
        constexpr uint8_t bytes[] = { 0x01, 0x02, 0x03 };
        auto crc = static_cast<uint8_t>(0);

        for(auto byte : bytes)
        {
            crc = Crc8<>::UpdateValue(crc, byte);
        }

        return crc == Crc8<>::Calculate(Span<const uint8_t>(bytes));
    }(), "CRC8 incremental update failed");

    // The check values that https://reveng.sourceforge.io/crc-catalogue/ gives, each the CRC of testData.
    static_assert(Crc8<0x31, 0, true>::Calculate(Span<const uint8_t>(testData)) == 0xA1, "CRC-8/MAXIM-DOW failed");
    static_assert(Crc16<0x8005, 0xFFFF, true>::Calculate(Span<const uint8_t>(testData)) == 0x4B37,
        "CRC-16/MODBUS failed");
    static_assert(Crc16<0x1021, 0xFFFF, true, 0xFFFF>::Calculate(Span<const uint8_t>(testData)) == 0x906E,
        "CRC-16/IBM-SDLC failed");
    static_assert(Crc32<>::Calculate(Span<const uint8_t>(testData)) == 0xCBF43926, "CRC-32/ISO-HDLC failed");
    static_assert(Crc32<0x1EDC6F41>::Calculate(Span<const uint8_t>(testData)) == 0xE3069283, "CRC-32/ISCSI failed");

    using Crc64 = Crc<uint64_t, 0x42F0E1EBA9EA3693, UINT64_MAX, true, UINT64_MAX>;
    static_assert(Crc64::Calculate(Span<const uint8_t>(testData)) == 0x995DC9BBDF1939FA, "CRC-64/XZ failed");

    // An initial value that isn't the same reversed.
    static_assert(Crc16<0x1021, 0xC6C6, true>::Calculate(Span<const uint8_t>(testData)) == 0xBF05,
        "CRC-16/ISO-IEC-14443-3-A failed");

    // A final XOR without reflection.
    static_assert(Crc32<0x04C11DB7, 0xFFFFFFFF, false>::Calculate(Span<const uint8_t>(testData)) == 0xFC891918,
        "CRC-32/BZIP2 failed");

    static_assert([]{
        // What ends every PNG: a chunk with no data, so the CRC is of its type alone.
        constexpr uint8_t type[] = { 'I', 'E', 'N', 'D' };
        return Crc32<>::Calculate(Span<const uint8_t>(type)) == 0xAE426082;
    }(), "PNG's CRC failed");

    // In parts, every way there is to do it. Crc32's final XOR must be undone before each part.
    static_assert([]{
        Span<const uint8_t> data(testData);
        auto expected = Crc32<>::Calculate(data);

        Crc32<> crc;
        auto empty = crc.GetValue();
        crc.Update(data.Take(4));
        auto partial = crc.GetValue();

        for(auto byte : data.Skip(4))
        {
            crc.Update(byte);
        }

        auto byByte = Crc32<>::Calculate(Span<const uint8_t>());

        for(auto byte : data)
        {
            byByte = Crc32<>::UpdateValue(byByte, byte);
        }

        auto whole = crc.GetValue();
        crc.Reset();

        return empty == 0
            && partial == Crc32<>::Calculate(data.Take(4))
            && whole == expected
            && byByte == expected
            && Crc32<>::Calculate(data.Skip(4), partial) == expected
            && crc.GetValue() == empty;
    }(), "CRC-32 in parts failed");
}
