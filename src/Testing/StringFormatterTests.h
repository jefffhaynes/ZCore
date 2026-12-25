#pragma once

#include <limits>

#include "StringFormatter.h"
#include "CoreString.h"

namespace StringFormatterTests
{
    template<uint32_t Length, typename... Args>
    constexpr bool Formats(String expected, String format, Args... args)
    {
        Array<char, Length> buffer;
        String text;
        return StringFormatter::Format(buffer, text, format, args...) == ReturnCode::Success && text == expected;
    }

    // A failure empties the text.
    template<uint32_t Length, typename... Args>
    constexpr bool Fails(ReturnCode expected, String format, Args... args)
    {
        Array<char, Length> buffer;
        String text = "before";
        return StringFormatter::Format(buffer, text, format, args...) == expected && text.IsEmpty();
    }

    // Text
    static_assert(Formats<16>("Hello, World!", "Hello, World!"), "Format method failed");
    static_assert(Formats<32>("こんにちは: 42", "こんにちは: %d", 42), "Format method failed for non-ASCII characters");
    static_assert(Formats<16>("Tab\\ttest", "Tab\\ttest"), "Format method failed for a backslash");
    static_assert(Formats<16>("Hello, %!", "Hello, %%!"), "Format method failed for an escaped percent");

    // Several arguments
    static_assert(Formats<16>("Hello, 1 2 3!", "Hello, %d %d %d!", 1, 2, 3), "Format method failed");
    static_assert(Formats<24>("123", "%d%d%d", 1, 2, 3), "Format method failed for adjacent specifiers");
    static_assert(Formats<24>("Hello, 1.0 2.00 3!", "Hello, %.1f %.2f %d!", 1.0f, 2.0f, 3u), "Format method failed");
    static_assert(Formats<48>("Int: 42, Float: 3.14, Hex: ff", "Int: %d, Float: %.2f, Hex: %x", 42, 3.14f, 255),
        "Format method failed");
    static_assert(Formats<100>("123456 A BC \t1.00\t2.00\t3.00\t4.00\t5.00\t6.000\t7.000\t8.000\r\n",
        "%6d %c %s \t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%.3f\t%.3f\t%.3f\r\n",
        123456, 'A', "BC", 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f), "Format method failed");
    static_assert(Formats<16>("1", "%d", 1, 2), "Format method failed for an argument too many");

    // Whole numbers
    static_assert(Formats<16>("Hello, 42!", "Hello, %d!", 42) && Formats<16>("42", "%i", 42)
        && Formats<24>("Negative: -42", "Negative: %d", -42), "Format method failed");
    static_assert(Formats<16>("0 0", "%d %x", 0, 0), "Format method failed for zero");
    static_assert(Formats<16>("-2147483648", "%d", -2147483647 - 1), "Format method failed for the lowest integer");
    static_assert(Formats<24>("4000000000 4000000000", "%u %d", 4000000000u, 4000000000u),
        "Format method failed past the signed range");
    static_assert(Formats<16>("4294967295", "%u", -1), "Format method failed for a negative number as unsigned");
    static_assert(Formats<16>("ffffffff ffff", "%x %hx", -1, -1), "Format method failed for hex");
    static_assert(Formats<64>("-9223372036854775808 18446744073709551615 123456789abcdef", "%lld %llu %llx",
        -9223372036854775807LL - 1, 18446744073709551615ULL, 0x123456789abcdefLL),
        "Format method failed for 64-bit integers");
    static_assert(Formats<24>("Short: 42", "Short: %hd", static_cast<short>(42))
        && Formats<32>("Long: 1234567890", "Long: %ld", 1234567890L)
        && Formats<16>("4 bytes", "%zu bytes", sizeof(uint32_t)), "Format method failed for a length modifier");
    static_assert(Formats<16>("1 0", "%d %d", true, false), "Format method failed for bool");

    enum class Color { Red, Green, Blue };
    enum class Wide : uint64_t { Value = 5000000000 };
    static_assert(Formats<16>("Color: 1", "Color: %d", Color::Green) && Formats<16>("5000000000", "%u", Wide::Value),
        "Format method failed for enums");

    // Width, padding and sign
    static_assert(Formats<24>("Padded:    42", "Padded: %5d", 42), "Format method failed for a width");
    static_assert(Formats<24>("Zero padded: 00042", "Zero padded: %05d", 42), "Format method failed for zero padding");
    static_assert(Formats<16>("Positive: +42", "Positive: %+d", 42), "Format method failed for a plus sign");
    static_assert(Formats<24>("-0042 +0042   -42", "%05d %+05d %5d", -42, 42, -42),
        "Format method put zeros ahead of the sign, or spaces after it");
    static_assert(Formats<24>("   3.142|-003.142|+2.5", "%8.3f|%08.3f|%+.1f", 3.14159f, -3.14159f, 2.5f),
        "Format method failed for a float's width, zero padding or sign");

    // Floats
    static_assert(Formats<24>("Hello, 42.00!", "Hello, %.2f!", 42.0f) && Formats<24>("-42.00", "%.2f", -42.0f)
        && Formats<24>("1.0 2.00 3.000", "%.1f %.2f %.3f", 1.0f, 2.0f, 3.0f), "Format method failed for floats");
    static_assert(Formats<24>("1.0", "%.1f", 0.99f), "Format method failed for a fraction that rounds up to one");
    static_assert(Formats<16>("42 2", "%.0f %.0f", 42.0f, 1.6f), "Format method failed for a float without a fraction");

    // Strings and characters
    static_assert(Formats<16>("String: test", "String: %s", "test") && Formats<24>("Char: A", "Char: %c", 'A'),
        "Format method failed");
    static_assert(Formats<16>("Empty: ''", "Empty: '%s'", ""), "Format method failed for an empty string argument");
    static_assert(Formats<16>("Hello, World!", "%s, %s!", String("Hello"), StringLiteral("World")),
        "Format method failed for String and StringLiteral arguments");
    static_assert(Formats<16>("Hello", "%s", String("Hello, World!").Take(5)),
        "Format method failed for a string argument that isn't null-terminated");
    static_assert(Formats<16>("3", String("%d apples").Take(2), 3),
        "Format method failed for a format that isn't null-terminated");
    static_assert(Formats<64>("Hello, World, here's a float: 1.234!", "Hello, %s, here's a float: %.3f!",
        StringLiteral("World").GetData(), 1.234f), "Format method failed for a C string");
    static_assert([]{
        char name[] = "test";
        return Formats<16>("String: test", "String: %s", name);
    }(), "Format method failed for a mutable C string");

    // Text that's empty, as it should be
    static_assert(Formats<16>("", "") && Formats<16>("", "%s", ""), "Format method failed for text that's empty");
    static_assert([]{
        String text = "before";
        return StringFormatter::Format(Span<char>(), text, "") == ReturnCode::Success && text.IsEmpty();
    }(), "Format method failed for text that's empty, without a buffer");

    // Text that fills the buffer
    static_assert(Formats<13>("Hello, World!", "Hello, World!") && Formats<5>("-1.50", "%.2f", -1.5f)
        && Formats<12>("192.168.1.10", "%d.%d.%d.%d", 192, 168, 1, 10), "Format method failed for text that just fits");
    static_assert([]{
        Array<char, 8> buffer;
        String text;
        buffer.Fill('#');
        auto rc = StringFormatter::Format(buffer, text, "%d", 42);
        return rc == ReturnCode::Success && text == String("42") && String(buffer.Skip(2)) == String("######");
    }(), "Format method wrote past the text");

    // Text that doesn't fit
    static_assert(Fails<12>(ReturnCode::InvalidLength, "Hello, World!"), "Format method failed for long text");
    static_assert(Fails<16>(ReturnCode::InvalidLength, "Hello, %d!", 123456789)
        && Fails<16>(ReturnCode::InvalidLength, "Hello, %x!", 12345678901)
        && Fails<11>(ReturnCode::InvalidLength, "%d.%d.%d.%d", 192, 168, 1, 10)
        && Fails<8>(ReturnCode::InvalidLength, "%d.%d.%d.%d", 192, 168, 1, 10), "Format method failed for a long number");
    static_assert(Fails<16>(ReturnCode::InvalidLength, "Hello, %.2f!", 123456789.0f)
        && Fails<4>(ReturnCode::InvalidLength, "%.2f", -1.5f)
        && Fails<7>(ReturnCode::InvalidLength, "%8.3f", 3.14159f), "Format method failed for a long float");
    static_assert(Fails<4>(ReturnCode::InvalidLength, "%5d", 42), "Format method failed for long padding");
    static_assert(Fails<8>(ReturnCode::InvalidLength, "Name: %s", "test")
        && Fails<6>(ReturnCode::InvalidLength, "Char: %c", 'A')
        && Fails<3>(ReturnCode::InvalidLength, "100%%"), "Format method failed for a long string or character");
    static_assert([]{
        String text = "before";
        return StringFormatter::Format(Span<char>(), text, "Hello!") == ReturnCode::InvalidLength && text.IsEmpty();
    }(), "Format method failed without a buffer");

    // Specifiers without an argument
    static_assert(Fails<16>(ReturnCode::InvalidArgument, "Hello, %d %d %d!", 1, 2)
        && Fails<16>(ReturnCode::InvalidArgument, "Invalid % format")
        && Fails<16>(ReturnCode::InvalidArgument, "Ends with %"), "Format method took a specifier without an argument");

    // Specifiers that aren't supported, or not for their argument
    static_assert(Fails<16>(ReturnCode::NotSupported, "Hello, %q!", 42) && Fails<16>(ReturnCode::NotSupported, "%o", 42)
        && Fails<16>(ReturnCode::NotSupported, "%*d", 5, 42) && Fails<32>(ReturnCode::NotSupported, "%e", 12345.6789)
        && Fails<16>(ReturnCode::NotSupported, "%8s", "test"), "Format method took a specifier it doesn't support");
    static_assert(Fails<24>(ReturnCode::NotSupported, "Hello, %.100f!", 42.0f), "Format method took a huge precision");
    static_assert(Fails<16>(ReturnCode::NotSupported, "%d", 1.5f) && Fails<16>(ReturnCode::NotSupported, "%f", 1)
        && Fails<16>(ReturnCode::NotSupported, "%s", 1) && Fails<16>(ReturnCode::NotSupported, "%d", "test")
        && Fails<16>(ReturnCode::NotSupported, "%p", static_cast<const int*>(nullptr)),
        "Format method took a specifier that doesn't suit its argument");

    // Arguments that can't be written
    static_assert(Fails<24>(ReturnCode::OutOfRange, "%.1f", 1e10f)
        && Fails<24>(ReturnCode::OutOfRange, "%.1f", std::numeric_limits<float>::infinity())
        && Fails<24>(ReturnCode::OutOfRange, "%.1f", -std::numeric_limits<float>::infinity())
        && Fails<24>(ReturnCode::OutOfRange, "%.1f", std::numeric_limits<float>::quiet_NaN()),
        "Format method took a float that's too large, or not a number");
    static_assert(Fails<16>(ReturnCode::NullArgument, "%s", static_cast<const char*>(nullptr)),
        "Format method took a null C string");
}
