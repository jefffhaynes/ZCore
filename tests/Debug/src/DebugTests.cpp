#include <limits>
#include <zephyr/ztest.h>
#include "Debug.h"
#include "SpanWriter.h"

using namespace ZCore;

namespace
{
    constexpr float NotANumber = std::numeric_limits<float>::quiet_NaN();

    Array<char, 1024> printed;
    SpanWriter<char> printer(printed);

    bool isFull = false;

    String GetPrinted()
    {
        return printer.GetWrittenSpan();
    }

    void Before(void*)
    {
        printer.Reset();
        isFull = false;
    }
}

extern "C" unsigned SEGGER_RTT_Write(unsigned, const void* data, unsigned length)
{
    if(isFull)
    {
        return 0;
    }

    auto rc = printer.Write(Span<const char>(static_cast<const char*>(data), length));
    return rc == ReturnCode::Success ? length : 0;
}

ZTEST_SUITE(debug, nullptr, nullptr, Before, nullptr, nullptr);

ZTEST(debug, test_a_line_is_formatted_and_ended)
{
    zassert_equal(Debug::WriteLine("%d %.1f", 42, 1.5f), ReturnCode::Success);
    zassert_true(GetPrinted() == String("42 1.5\r\n"));
}

ZTEST(debug, test_an_empty_text_is_a_success)
{
    zassert_equal(Debug::Write("%s", ""), ReturnCode::Success);
    zassert_true(GetPrinted().IsEmpty());
}

ZTEST(debug, test_text_that_cant_be_formatted_is_reported_and_left_as_it_is)
{
    zassert_equal(Debug::Write("a %.1f", NotANumber), ReturnCode::OutOfRange);
    zassert_equal(Debug::Write(" b %X", 42), ReturnCode::NotSupported);
    zassert_equal(Debug::Write(" c %300d", 42), ReturnCode::InvalidLength);
    zassert_true(GetPrinted() == String("a %.1f b %X c %300d"));
}

ZTEST(debug, test_text_there_was_no_room_for_is_reported)
{
    isFull = true;
    zassert_equal(Debug::Write("text"), ReturnCode::OutOfMemory);
    zassert_equal(Debug::Write("%d", 42), ReturnCode::OutOfMemory);
}

ZTEST(debug, test_a_line_that_cant_be_formatted_still_ends)
{
    zassert_equal(Debug::WriteLine("%.1f", NotANumber), ReturnCode::OutOfRange);
    zassert_true(GetPrinted() == String("%.1f\r\n"));
}

ZTEST(debug, test_a_color_ends_with_its_text)
{
    zassert_equal(Debug::Write("%d", 42, DebugColor::Red), ReturnCode::Success);
    zassert_true(GetPrinted() == String(RTT_CTRL_TEXT_RED "42" RTT_CTRL_RESET));
}

ZTEST(debug, test_a_color_ends_when_its_text_cant_be_formatted)
{
    zassert_equal(Debug::Write("%.1f", NotANumber, DebugColor::Red), ReturnCode::OutOfRange);
    zassert_true(GetPrinted() == String(RTT_CTRL_TEXT_RED "%.1f" RTT_CTRL_RESET));
}

ZTEST(debug, test_data_goes_on_after_a_value_that_cant_be_formatted)
{
    Array<float, 3> data = {1.0f, NotANumber, 3.0f};

    zassert_equal(Debug::WriteData(data.AsSpan()), ReturnCode::OutOfRange);
    zassert_true(GetPrinted() == String("Data: 1.00, %.2f, 3.00, \r\n"));
}

ZTEST(debug, test_bytes_are_two_digits)
{
    Array<int8_t, 2> data = {-1, 5};

    zassert_equal(Debug::WriteData(data.AsSpan()), ReturnCode::Success);
    zassert_true(GetPrinted() == String("Data: 0xff 0x05 \r\n"));
}
