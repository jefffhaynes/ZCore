#pragma once

#include "SpanReader.h"

namespace ZCore
{

static_assert(SpanReader<int>(Span<int>()).ReadSpan(0).GetLength() == 0);
static_assert(SpanReader<int>(Span<int>()).ReadSpan(1).GetLength() == 0);

static_assert([]() constexpr
{
    int data[] = { 1, 2, 3 };
    SpanReader<int> reader(data);
    auto span = reader.ReadSpan(2);
    auto expected = Span<int>(data).Take(2);
    return span.SequenceEquals(expected);
}());

static_assert([]() constexpr
{
    int data[] = { 1, 2, 3 };
    SpanReader<int> reader(data);
    auto span = reader.ReadSpan(3);
    auto expected = Span<int>(data);
    return span.SequenceEquals(expected);
}());

static_assert([]() constexpr
{
    int data[] = { 1, 2, 3 };
    SpanReader<int> reader(data);
    auto span = reader.ReadSpan(4);
    auto expected = Span<int>(data);
    return span.SequenceEquals(expected);
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2, 3, 4 };
    SpanReader<uint8_t> reader(data);
    int value = 0;
    auto rc = reader.Read(value);
    return rc == ReturnCode::Success && value == 0x04030201;
}());

enum class TestEnum
{
    Value1 = 1,
    Value2 = 2,
    Value3 = 3
};

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 0, 0, 0 };
    SpanReader<uint8_t> reader(data);
    TestEnum value = TestEnum::Value1;
    auto rc = reader.Read(value);
    return rc == ReturnCode::Success && value == TestEnum::Value1;
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2, 3, 4 };
    SpanReader<uint8_t> reader(data);
    
    Array<uint8_t, 4> value;
    auto rc = reader.Read(value.AsSpan());
    return rc == ReturnCode::Success && value[0] == 0x01 && value[1] == 0x02 && value[2] == 0x03 && value[3] == 0x04;
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 0x8E, 0xA1, 0x00, 0x0C, 0x12, 0x34, 0x56, 0x78 };
    SpanReader<uint8_t> reader(data, Endianness::BigEndian);
    uint8_t first = 0;
    uint8_t second = 0;
    uint16_t length = 0;
    uint32_t value = 0;

    return reader.Read(first) == ReturnCode::Success && reader.Read(second) == ReturnCode::Success
        && reader.Read(length) == ReturnCode::Success && reader.Read(value) == ReturnCode::Success
        && first == 0x8E && second == 0xA1 && length == 12 && value == 0x12345678;
}());

static_assert([]() constexpr
{
    constexpr uint8_t data[] = { 0x00, 0x00, 0x00, 0x02 };
    SpanReader<const uint8_t> reader(data, Endianness::BigEndian);
    TestEnum value = TestEnum::Value1;
    auto rc = reader.Read(value);
    return rc == ReturnCode::Success && value == TestEnum::Value2;
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 0x00, 0x00, 0x80, 0x3F };
    SpanReader<uint8_t> reader(data);
    float value = 0;
    auto rc = reader.Read(value);
    return rc == ReturnCode::Success && value == 1.0f;
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2, 3 };
    SpanReader<uint8_t> reader(data);
    uint32_t tooBig = 0;
    uint16_t value = 0;
    return reader.Read(tooBig) == ReturnCode::InvalidLength
        && reader.Read(value) == ReturnCode::Success && value == 0x0201;
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2, 3 };
    SpanReader<uint8_t> reader(data);
    Array<uint8_t, 4> tooBig;
    uint16_t value = 0;
    return reader.Read(tooBig.AsSpan()) == ReturnCode::InvalidLength
        && reader.Read(value) == ReturnCode::Success && value == 0x0201;
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 'h', 'i', 0, 'x', 0, 'n', 'o' };
    SpanReader<uint8_t> reader(data);
    char first[3] = {};
    char tooSmall[1] = { 'z' };
    char second[4] = {};
    char unterminated[8] = { 'z' };
    uint8_t next = 0;

    return reader.ReadString(Span<char>(first)) == ReturnCode::Success && first[0] == 'h' && first[2] == 0
        && reader.ReadString(Span<char>(tooSmall)) == ReturnCode::InvalidLength && tooSmall[0] == 'z'
        && reader.ReadString(Span<char>(second)) == ReturnCode::Success && second[0] == 'x' && second[1] == 0
        && reader.ReadString(Span<char>(unterminated)) == ReturnCode::InvalidLength && unterminated[0] == 'z'
        && reader.Read(next) == ReturnCode::Success && next == 'n';
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2 };
    SpanReader<uint8_t> reader(data);
    Array<uint8_t, 2> value;
    return reader.Read(value) == ReturnCode::Success && value[0] == 1 && value[1] == 2;
}());

static_assert([]() constexpr
{
    uint8_t data[] = { 0x8E, 0xA1, 0x00, 0x0C, 0x12, 0x34, 0x56, 0x78, 0xAB, 0xCD, 0x00, 0x00, 0x00, 0x02 };
    SpanReader<uint8_t> reader(data, Endianness::BigEndian);
    uint8_t first = 0;
    uint8_t second = 0;
    uint16_t length = 0;
    uint32_t value = 0;
    Array<uint8_t, 2> address;
    TestEnum kind = TestEnum::Value1;
    uint8_t next = 0;

    auto rc = reader.Read(first, second, length, value, address.AsSpan(), kind);

    return rc == ReturnCode::Success && first == 0x8E && second == 0xA1 && length == 12 && value == 0x12345678
        && address.Get<0>() == 0xAB && address.Get<1>() == 0xCD && kind == TestEnum::Value2
        && reader.Read(next) == ReturnCode::InvalidLength;
}(), "Several values in one call weren't each read at their own width");

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2, 3 };
    SpanReader<uint8_t> reader(data);
    uint8_t first = 0;
    uint32_t tooLong = 0;
    uint16_t rest = 0;

    return reader.Read(first, tooLong) == ReturnCode::InvalidLength
        && reader.Read(first, rest) == ReturnCode::Success && first == 1 && rest == 0x0302;
}(), "Several values that aren't all there left some of them consumed");

static_assert([]() constexpr
{
    constexpr uint8_t data[] = { 1, 2, 3 };
    SpanReader<const uint8_t> reader(data);
    uint8_t first = 0;
    Array<uint8_t, 2> rest;

    return reader.Read(first, rest) == ReturnCode::Success && first == 1 && rest.Get<0>() == 2 && rest.Get<1>() == 3;
}(), "Several values in one call failed for a reader of constant bytes");

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2, 3, 4, 5 };
    SpanReader<uint8_t> reader(data);
    uint32_t value = 0;

    return reader.GetRemaining() == 5
        && reader.Read(value) == ReturnCode::Success && reader.GetRemaining() == 1
        && reader.Read(value) == ReturnCode::InvalidLength && reader.GetRemaining() == 1
        && reader.ReadSpan(9).GetLength() == 1 && reader.GetRemaining() == 0 && reader.GetRemainingSpan().IsEmpty();
}(), "GetRemaining method failed");

static_assert([]() constexpr
{
    uint8_t data[] = { 1, 2, 3 };
    SpanReader<uint8_t> reader(data);
    uint8_t value = 0;

    auto rc = reader.Read(value);
    auto rest = reader.GetRemainingSpan();

    return rc == ReturnCode::Success && rest.GetLength() == 2 && rest.Get(0, value) == ReturnCode::Success && value == 2
        && reader.GetRemaining() == 2;
}(), "GetRemainingSpan method failed, or consumed what it gave");

}
