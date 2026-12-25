#include <limits>
#include <zephyr/ztest.h>
#include "Debug.h"
#include "SpanWriter.h"

namespace
{
    constexpr float NotANumber = std::numeric_limits<float>::quiet_NaN();

    Array<char, 1024> printed;
    SpanWriter<char> printer(printed);

    String GetPrinted()
    {
        return printer.GetWrittenSpan();
    }

    void Before(void*)
    {
        printer.Reset();
    }
}

extern "C" unsigned SEGGER_RTT_Write(unsigned, const void* data, unsigned length)
{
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

ZTEST(debug, test_text_that_cant_be_formatted_is_reported)
{
    zassert_equal(Debug::Write("%.1f", NotANumber), ReturnCode::OutOfRange);
    zassert_equal(Debug::Write("%X", 42), ReturnCode::NotSupported);
    zassert_equal(Debug::Write("%300d", 42), ReturnCode::InvalidLength);
    zassert_true(GetPrinted().IsEmpty());
}

ZTEST(debug, test_a_line_that_cant_be_formatted_still_ends)
{
    zassert_equal(Debug::WriteLine("%.1f", NotANumber), ReturnCode::OutOfRange);
    zassert_true(GetPrinted() == String("\r\n"));
}

ZTEST(debug, test_a_color_ends_with_its_text)
{
    zassert_equal(Debug::Write("%d", 42, DebugColor::Red), ReturnCode::Success);
    zassert_true(GetPrinted() == String(RTT_CTRL_TEXT_RED "42" RTT_CTRL_RESET));
}

ZTEST(debug, test_a_color_ends_when_its_text_cant_be_formatted)
{
    zassert_equal(Debug::Write("%.1f", NotANumber, DebugColor::Red), ReturnCode::OutOfRange);
    zassert_true(GetPrinted() == String(RTT_CTRL_TEXT_RED RTT_CTRL_RESET));
}

ZTEST(debug, test_data_goes_on_after_a_value_that_cant_be_formatted)
{
    Array<float, 3> data = {1.0f, NotANumber, 3.0f};

    zassert_equal(Debug::WriteData(data.AsSpan()), ReturnCode::OutOfRange);
    zassert_true(GetPrinted() == String("Data: 1.00, 3.00, \r\n"));
}
