#pragma once

#include "SpanWriter.h"
#include "Array.h"

namespace ZCore
{

static_assert([]() constexpr
{
    int data[3] = { 0 };
    SpanWriter<int> writer(data);
    int data2[3] = { 1, 2, 3 };
    auto rc = writer.Write(data2);
    return rc == ReturnCode::Success && writer.GetWritten() == 3 && data[0] == 1 && data[1] == 2 && data[2] == 3;
}());

static_assert([]() constexpr
{
    int data[3] = { 0 };
    SpanWriter<int> writer(data);
    int data2[3] = { 1, 2, 3 };
    auto rc = writer.Write(data2);
    
    if(rc != ReturnCode::Success)
    {
        return false;
    }

    auto written = writer.GetWrittenSpan();
    auto expected = Span<int>(data);
    return written.SequenceEquals(expected);
}());

static_assert([]() constexpr
{
    int data[3] = { 0 };
    SpanWriter<int> writer(data);
    int data2[4] = { 1, 2, 3, 4 };
    auto rc = writer.Write(data2);
    return rc == ReturnCode::InvalidLength && writer.GetWritten() == 0;
}());

static_assert([]() constexpr
{
    Array<int, 3> data;
    SpanWriter<int> writer(data);
    int data2[3] = { 1, 2, 3 };
    auto rc = writer.Write(data2);
    auto expected = Span<int>(data2);
    return rc == ReturnCode::Success && writer.GetWritten() == 3 && data.SequenceEquals(expected);
}());

static_assert([]() constexpr
{
    Array<int, 3> data;
    SpanWriter<int> writer(data);
    int data2[3] = { 1, 2, 3 };
    auto rc = writer.Write(data2);
    
    if(rc != ReturnCode::Success)
    {
        return false;
    }

    auto written = writer.GetWrittenSpan();
    auto expected = Span<int>(data);
    return written.SequenceEquals(expected);
}());

static_assert([]() constexpr
{
    Array<uint8_t, 4> data;
    SpanWriter<uint8_t> writer(data);
    
    int value = 0x12345678;
    auto rc = writer.Write(value);
    
    if(rc != ReturnCode::Success)
    {
        return false;
    }

    auto written = writer.GetWrittenSpan();
    uint8_t expected[] = { 0x78, 0x56, 0x34, 0x12 };
    return written.SequenceEquals(Span<uint8_t>(expected));
}());

static_assert([]() constexpr
{
    Array<uint8_t, 8> data;
    SpanWriter<uint8_t> writer(data, Endianness::BigEndian);

    auto rc = writer.Write(uint8_t{0x8E});
    rc = rc == ReturnCode::Success ? writer.Write(uint8_t{0xA1}) : rc;
    rc = rc == ReturnCode::Success ? writer.Write(uint16_t{12}) : rc;
    rc = rc == ReturnCode::Success ? writer.Write(uint32_t{0x12345678}) : rc;

    uint8_t expected[] = { 0x8E, 0xA1, 0x00, 0x0C, 0x12, 0x34, 0x56, 0x78 };
    return rc == ReturnCode::Success && writer.GetWrittenSpan().SequenceEquals(Span<uint8_t>(expected));
}());

enum class TestCommand : uint16_t
{
    Reset = 0x0102
};

static_assert([]() constexpr
{
    Array<uint8_t, 6> data;
    SpanWriter<uint8_t> writer(data, Endianness::BigEndian);

    auto rc = writer.Write(1.0f);
    rc = rc == ReturnCode::Success ? writer.Write(TestCommand::Reset) : rc;

    uint8_t expected[] = { 0x3F, 0x80, 0x00, 0x00, 0x01, 0x02 };
    return rc == ReturnCode::Success && writer.GetWrittenSpan().SequenceEquals(Span<uint8_t>(expected));
}());

static_assert([]() constexpr
{
    Array<uint8_t, 3> data;
    data.Fill(0xAA);
    SpanWriter<uint8_t> writer(data);
    auto rc = writer.Write(uint32_t{0x12345678});
    return rc == ReturnCode::InvalidLength && writer.GetWritten() == 0 && data[0] == 0xAA && data[2] == 0xAA;
}());

static_assert([]() constexpr
{
    int data[2] = { 0 };
    int expected[] = { 300, -2 };
    SpanWriter<int> writer(data);

    auto rc = writer.Write(300);
    rc = rc == ReturnCode::Success ? writer.Write(-2) : rc;

    return rc == ReturnCode::Success && writer.GetWrittenSpan().SequenceEquals(expected)
        && writer.Write(1) == ReturnCode::InvalidLength && writer.GetWritten() == 2;
}(), "A single value went through a byte");

static_assert([]() constexpr
{
    Array<char, 2> data;
    SpanWriter<char> writer(data);

    auto rc = writer.Write('o');
    rc = rc == ReturnCode::Success ? writer.Write('k') : rc;

    return rc == ReturnCode::Success && String(writer.GetWrittenSpan()) == String("ok")
        && writer.Write('!') == ReturnCode::InvalidLength;
}(), "Writing characters failed");

enum class SpanWriterTestKind : uint16_t
{
    Report = 0x0203
};

static_assert([]() constexpr
{
    Array<uint8_t, 11> data;
    Array<uint8_t, 11> expected = { 0x8E, 0x00, 0x0C, 0x12, 0x34, 0x56, 0x78, 0xAB, 0xCD, 0x02, 0x03 };
    Array<uint8_t, 2> address = { 0xAB, 0xCD };
    uint8_t type = 0x8E;
    uint16_t length = 12;
    uint32_t value = 0x12345678;
    SpanWriter<uint8_t> writer(data, Endianness::BigEndian);

    auto rc = writer.Write(type, length, value, address.AsSpan(), SpanWriterTestKind::Report);

    return rc == ReturnCode::Success && writer.IsFull() && data.SequenceEquals(expected);
}(), "Several values in one call weren't each written at their own width");

static_assert([]() constexpr
{
    Array<uint8_t, 5> data;
    uint8_t first = 1;
    uint16_t second = 2;
    uint32_t third = 3;
    SpanWriter<uint8_t> writer(data);

    return writer.Write(first, second, third) == ReturnCode::InvalidLength && writer.GetWritten() == 0
        && writer.Write(first, third) == ReturnCode::Success && writer.IsFull();
}(), "Several values that don't all fit left some of them written");

static_assert([]() constexpr
{
    Array<int, 3> data;
    Array<int, 3> expected = { 300, -2, 7 };
    SpanWriter<int> writer(data);

    return writer.Write(300, -2, 7) == ReturnCode::Success && data.SequenceEquals(expected)
        && writer.Write(1, 2) == ReturnCode::InvalidLength;
}(), "Several values in one call failed for a writer of something other than bytes");

static_assert([]() constexpr
{
    Array<char, 8> data;
    SpanWriter<char> writer(data);

    auto rc = writer.Write(String("GET "), String("/a"), '\r', '\n');

    return rc == ReturnCode::Success && String(writer.GetWrittenSpan()) == String("GET /a\r\n");
}(), "Several pieces of text in one call failed");

static_assert([]() constexpr
{
    Array<uint8_t, 6> data;
    SpanWriter<uint8_t> writer(data);
    uint32_t value = 1;

    return writer.GetRemaining() == 6
        && writer.Write(value) == ReturnCode::Success && writer.GetRemaining() == 2
        && writer.Write(value) == ReturnCode::InvalidLength && writer.GetRemaining() == 2
        && writer.Write(static_cast<uint16_t>(1)) == ReturnCode::Success && writer.GetRemaining() == 0;
}(), "GetRemaining method failed");

static_assert([]() constexpr
{
    Array<uint32_t, 3> data;
    SpanWriter<uint32_t> writer(data);

    auto rc = writer.Write(1u);
    auto remaining = writer.GetRemaining();
    writer.Reset();

    return rc == ReturnCode::Success && remaining == 2 && writer.GetRemaining() == 3
        && SpanWriter<uint8_t>(Span<uint8_t>()).GetRemaining() == 0;
}(), "GetRemaining method doesn't count elements, or failed after a reset or without a buffer");

static_assert([]() constexpr
{
    Array<char, 8> data;
    SpanWriter<char> writer(data);

    auto rc = writer.Write("GET ");
    rc = rc == ReturnCode::Success ? writer.Write("/a", '\r', "\n") : rc;

    return rc == ReturnCode::Success && String(writer.GetWrittenSpan()) == String("GET /a\r\n");
}(), "Quoted text was written with its terminator");

static_assert([]() constexpr
{
    Array<char, 3> data;
    SpanWriter<char> writer(data);
    const char letters[] = { 'a', 'b', 'c' };

    return writer.Write(letters) == ReturnCode::Success && String(writer.GetWrittenSpan()) == String("abc");
}(), "An array of characters lost its last one");

static_assert([]() constexpr
{
    Array<char, 8> data;
    SpanWriter<char> writer(data);
    char name[16] = "abc";

    return writer.Write(name, "\r\n") == ReturnCode::Success && String(writer.GetWrittenSpan()) == String("abc\r\n");
}(), "A buffer's text was written with what follows its terminator");

}
