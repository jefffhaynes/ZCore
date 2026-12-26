#pragma once

#include <limits>

#include "StringFormatter.h"
#include "CoreString.h"

namespace ZCore
{

namespace StringFormatterTests
{
     static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, World!");
        return formatted == String("Hello, World!");
    }(), "Format method failed");

    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %d!", 42);
        return formatted == String("Hello, 42!");
    }(), "Format method failed");

    // multiple arguments
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %d %d %d!", 1, 2, 3);
        return formatted == String("Hello, 1 2 3!");
    }(), "Format method failed");

    // floats
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %.2f!", 42.0f);
        return formatted == String("Hello, 42.00!");
    }(), "Format method failed");
    
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "%.1f", 0.99f);
        return formatted == String("1.0");
    }(), "Format method failed");

    // enum
    enum class Color { Red, Green, Blue };
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Color: %d", Color::Green);
        return formatted == String("Color: 1");
    }(), "Format method failed");

    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %x!", 42);
        return formatted == String("Hello, 2a!");
    }(), "Format method failed");

    // multiple arguments
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %.1f %.2f %.3f!", 1.0f, 2.0f, 3.0f);
        return formatted == String("Hello, 1.0 2.00 3.000!");
    }(), "Format method failed");

    // lots of arguments
    static_assert([]{
        Array<char, 100> buffer;
        auto debug = StringFormatter::Format(buffer, "%6d %c %s \t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%.3f\t%.3f\t%.3f\r\n", 
            123456, 'A', "BC", 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f);
        return debug == String("123456 A BC \t1.00\t2.00\t3.00\t4.00\t5.00\t6.000\t7.000\t8.000\r\n");
    }(), "Format method failed");

    // multiple arguments
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %.1f %.2f %d!", 1.0f, 2.0f, 3u);
        return formatted == String("Hello, 1.0 2.00 3!");
    }(), "Format method failed");

    // not enough arguments
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %d %d %d!", 1, 2);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // empty buffer
    static_assert([]{
        Span<char> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello!");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // empty format string
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // unsupported format specifier
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %q!", 42);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // escaped percent
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %%!");
        return formatted == String("Hello, %!");
    }(), "Format method failed");

    // huge precision
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %.100f!", 42.0f);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // not enough space
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %d!", 123456789);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // not enough space
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %.2f!", 123456789.0f);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // not enough space
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, %x!", 12345678901);
        return formatted.IsEmpty();
    }(), "Format method failed");

        // Negative integers
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Negative: %d", -42);
        return formatted == String("Negative: -42");
    }(), "Format method failed");

    // Negative floats
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Negative float: %.2f", -42.0f);
        return formatted == String("Negative float: -42.00");
    }(), "Format method failed");

    // Minimum field width
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Padded: %5d", 42);
        return formatted == String("Padded:    42");
    }(), "Format method failed");

    // Zero padding
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Zero padded: %05d", 42);
        return formatted == String("Zero padded: 00042");
    }(), "Format method failed");

    // // String arguments
    // static_assert([]{
    //     Array<char, 24> buffer;
    //     auto formatted = StringFormatter::Format(buffer, "String: %s", "test");
    //     return formatted == String("String: test");
    // }(), "Format method failed");

    // Character formatting
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Char: %c", 'A');
        return formatted == String("Char: A");
    }(), "Format method failed");

    // // Octal formatting
    // static_assert([]{
    //     Array<char, 24> buffer;
    //     auto formatted = StringFormatter::Format(buffer, "Octal: %o", 42);
    //     return formatted == String("Octal: 52");
    // }(), "Format method failed");

    // Unsigned integers
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "Unsigned: %u", 42u);
        return formatted == String("Unsigned: 42");
    }(), "Format method failed");

    // Combining multiple format specifiers
    static_assert([]{
        Array<char, 48> buffer;
        auto formatted = StringFormatter::Format(buffer, "Int: %d, Float: %.2f, Hex: %x", 42, 3.14f, 255);
        return formatted == String("Int: 42, Float: 3.14, Hex: ff");
    }(), "Format method failed");

    // // Exponential notation for floats
    // static_assert([]{
    //     Array<char, 32> buffer;
    //     auto formatted = StringFormatter::Format(buffer, "Scientific: %e", 12345.6789);
    //     return formatted == String("Scientific: 1.234568e+04");
    // }(), "Format method failed");

    // Short integers
    static_assert([]{
        Array<char, 24> buffer;
        short int value = 42;
        auto formatted = StringFormatter::Format(buffer, "Short: %hd", value);
        return formatted == String("Short: 42");
    }(), "Format method failed");

    // Long integers
    static_assert([]{
        Array<char, 32> buffer;
        long int value = 1234567890;
        auto formatted = StringFormatter::Format(buffer, "Long: %ld", value);
        return formatted == String("Long: 1234567890");
    }(), "Format method failed");

    // Adjacent format specifiers
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "%d%d%d", 1, 2, 3);
        return formatted == String("123");
    }(), "Format method failed");

    // Invalid format string (unmatched %)
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Invalid % format");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Null buffer
    static_assert([]{
        char* buffer = nullptr;
        auto formatted = StringFormatter::Format(Span<char>(buffer, 0), "Hello");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Buffer size exactly equal to required size
    static_assert([]{
        Array<char, 13> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, World!");
        return formatted == String("Hello, World!");
    }(), "Format method failed");

    // Text one character too long
    static_assert([]{
        Array<char, 12> buffer;
        auto formatted = StringFormatter::Format(buffer, "Hello, World!");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Numbers filling the buffer exactly
    static_assert([]{
        Array<char, 12> buffer;
        auto formatted = StringFormatter::Format(buffer, "%d.%d.%d.%d", 192, 168, 1, 10);
        return formatted == String("192.168.1.10");
    }(), "Format method failed");

    // Last number one character too long
    static_assert([]{
        Array<char, 11> buffer;
        auto formatted = StringFormatter::Format(buffer, "%d.%d.%d.%d", 192, 168, 1, 10);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Buffer full with text and arguments left
    static_assert([]{
        Array<char, 8> buffer;
        auto formatted = StringFormatter::Format(buffer, "%d.%d.%d.%d", 192, 168, 1, 10);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Padding that doesn't fit
    static_assert([]{
        Array<char, 4> buffer;
        auto formatted = StringFormatter::Format(buffer, "%5d", 42);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Float filling the buffer exactly
    static_assert([]{
        Array<char, 5> buffer;
        auto formatted = StringFormatter::Format(buffer, "%.2f", -1.5f);
        return formatted == String("-1.50");
    }(), "Format method failed");

    // Float one character too long
    static_assert([]{
        Array<char, 4> buffer;
        auto formatted = StringFormatter::Format(buffer, "%.2f", -1.5f);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // String argument that doesn't fit
    static_assert([]{
        Array<char, 8> buffer;
        auto formatted = StringFormatter::Format(buffer, "Name: %s", "test");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Character argument that doesn't fit
    static_assert([]{
        Array<char, 6> buffer;
        auto formatted = StringFormatter::Format(buffer, "Char: %c", 'A');
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Escaped percent that doesn't fit
    static_assert([]{
        Array<char, 3> buffer;
        auto formatted = StringFormatter::Format(buffer, "100%%");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Nothing written past the text
    static_assert([]{
        Array<char, 8> buffer;
        buffer.Fill('#');
        auto formatted = StringFormatter::Format(buffer, "%d", 42);
        return formatted == String("42") && String(buffer.Skip(2)) == String("######");
    }(), "Format method failed");

    // Format that isn't null-terminated
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, String("%d apples").Take(2), 3);
        return formatted == String("3");
    }(), "Format method failed");

    // Most negative integer
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%d", -2147483647 - 1);
        return formatted == String("-2147483648");
    }(), "Format method failed");

    // Zero
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%d %x", 0, 0);
        return formatted == String("0 0");
    }(), "Format method failed");

    // Widest hex, and the short modifier
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%x %hx", -1, -1);
        return formatted == String("ffffffff ffff");
    }(), "Format method failed");

    // Float too large for its whole part
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "%.1f", 1e10f);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Non-ASCII characters
    static_assert([]{
        Array<char, 32> buffer;
        auto formatted = StringFormatter::Format(buffer, "こんにちは: %d", 42);
        return formatted == String("こんにちは: 42");
    }(), "Format method failed");

    // Escaped characters
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Tab\\ttest");
        return formatted == String("Tab\\ttest");
    }(), "Format method failed");

    // Empty string argument
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Empty: '%s'", "");
        return formatted == String("Empty: ''");
    }(), "Format method failed");

    // String argument
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "String: %s", "test");
        return formatted == String("String: test");
    }(), "Format method failed");

    // // Width and precision specified dynamically
    // static_assert([]{
    //     Array<char, 24> buffer;
    //     int width = 5;
    //     auto formatted = StringFormatter::Format(buffer, "Dynamic: %*d", width, 42);
    //     return formatted == String("Dynamic:    42");
    // }(), "Format method failed");

    // // Pointer formatting
    // static_assert([]{
    //     Array<char, 32> buffer;
    //     int value = 42;
    //     auto formatted = StringFormatter::Format(buffer, "Pointer: %p", &value);
    //     return !formatted.IsEmpty(); // Platform-dependent output
    // }(), "Format method failed");

    // // Null pointer formatting
    // static_assert([]{
    //     Array<char, 32> buffer;
    //     int* ptr = nullptr;
    //     auto formatted = StringFormatter::Format(buffer, "Null ptr: %p", ptr);
    //     return formatted == String("Null ptr: (nil)");
    // }(), "Format method failed");

    // Exponential notation with small buffer
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Scientific: %e", 123456789.0);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Unmatched percent signs
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Unmatched % sign");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Percent signs at end of format string
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Ends with %");
        return formatted.IsEmpty();
    }(), "Format method failed");

    // Positive sign for positive numbers
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "Positive: %+d", 42);
        return formatted == String("Positive: +42");
    }(), "Format method failed");

    // // Special floating-point values (NaN, infinity)
    // static_assert([]{
    //     Array<char, 32> buffer;
    //     float nan_value = NAN;
    //     auto formatted = StringFormatter::Format(buffer, "NaN: %f", nan_value);
    //     return formatted == String("NaN: nan");
    // }(), "Format method failed");

    // static_assert([]{
    //     Array<char, 32> buffer;
    //     float inf_value = INFINITY;
    //     auto formatted = StringFormatter::Format(buffer, "Inf: %f", inf_value);
    //     return formatted == String("Inf: inf");
    // }(), "Format method failed");

    // Zero padding goes after the sign, and spaces before it
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "%05d %+05d %5d", -42, 42, -42);
        return formatted == String("-0042 +0042   -42");
    }(), "Format method failed");

    // Unsigned values past the signed range
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "%u %d", 4000000000u, 4000000000u);
        return formatted == String("4000000000 4000000000");
    }(), "Format method failed");

    // Negative integer as unsigned
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%u", -1);
        return formatted == String("4294967295");
    }(), "Format method failed");

    // 64-bit integers
    static_assert([]{
        Array<char, 64> buffer;
        auto formatted = StringFormatter::Format(buffer, "%lld %llu %llx",
            -9223372036854775807LL - 1, 18446744073709551615ULL, 0x123456789abcdefLL);
        return formatted == String("-9223372036854775808 18446744073709551615 123456789abcdef");
    }(), "Format method failed");

    // Enum with a 64-bit underlying type
    enum class Wide : uint64_t { Value = 5000000000 };
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%u", Wide::Value);
        return formatted == String("5000000000");
    }(), "Format method failed");

    // size_t
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%zu bytes", sizeof(uint32_t));
        return formatted == String("4 bytes");
    }(), "Format method failed");

    // bool
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%d %d", true, false);
        return formatted == String("1 0");
    }(), "Format method failed");

    // No decimal point without a fraction
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%.0f %.0f", 42.0f, 1.6f);
        return formatted == String("42 2");
    }(), "Format method failed");

    // Float width, zero padding and sign
    static_assert([]{
        Array<char, 24> buffer;
        auto formatted = StringFormatter::Format(buffer, "%8.3f|%08.3f|%+.1f", 3.14159f, -3.14159f, 2.5f);
        return formatted == String("   3.142|-003.142|+2.5");
    }(), "Format method failed");

    // Padded float that doesn't fit
    static_assert([]{
        Array<char, 7> buffer;
        auto formatted = StringFormatter::Format(buffer, "%8.3f", 3.14159f);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // String and StringLiteral arguments
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%s, %s!", String("Hello"), StringLiteral("World"));
        return formatted == String("Hello, World!");
    }(), "Format method failed");

    // String argument that isn't null-terminated
    static_assert([]{
        Array<char, 16> buffer;
        auto formatted = StringFormatter::Format(buffer, "%s", String("Hello, World!").Take(5));
        return formatted == String("Hello");
    }(), "Format method failed");

    // Mutable C string
    static_assert([]{
        Array<char, 16> buffer;
        char name[] = "test";
        auto formatted = StringFormatter::Format(buffer, "String: %s", name);
        return formatted == String("String: test");
    }(), "Format method failed");

    // Null C string
    static_assert([]{
        Array<char, 16> buffer;
        const char* missing = nullptr;
        auto formatted = StringFormatter::Format(buffer, "%s", missing);
        return formatted.IsEmpty();
    }(), "Format method failed");

    // string literal
    static_assert([]{
        Array<char, 64> buffer;
        StringLiteral literal("World");
        auto formatted = StringFormatter::Format(buffer, "Hello, %s, here's a float: %.3f!", literal.GetData(), 1.234f);
        return formatted == String("Hello, World, here's a float: 1.234!");
    }(), "Format method failed");

    // Format into a SpanWriter, which has "a" in it already
    template<uint32_t Length, typename... Args>
    constexpr bool Adds(String expected, String format, Args... args)
    {
        Array<char, Length> buffer;
        SpanWriter<char> writer(buffer);
        return writer.Write('a') == ReturnCode::Success
            && StringFormatter::Format(writer, format, args...) == ReturnCode::Success
            && String(writer.GetWrittenSpan()) == expected;
    }

    // A failure leaves the writer where it was, even with room for a part of the text.
    template<uint32_t Length, typename... Args>
    constexpr bool FailsToAdd(ReturnCode expected, String format, Args... args)
    {
        Array<char, Length> buffer;
        SpanWriter<char> writer(buffer);
        return writer.Write('a') == ReturnCode::Success
            && StringFormatter::Format(writer, format, args...) == expected
            && String(writer.GetWrittenSpan()) == String("a");
    }

    static_assert(Adds<16>("a1 of 3", "%d of %d", 1, 3) && Adds<16>("a!", "!"), "Format method failed for a writer");
    static_assert(Adds<16>("a", "") && Adds<16>("a", "%s", ""), "Format method failed for a writer and an empty text");
    static_assert(Adds<4>("a123", "%d", 123), "Format method failed for a writer and a text that just fits");

    static_assert([]{
        Array<char, 8> buffer;
        SpanWriter<char> writer(buffer);
        return StringFormatter::Format(writer, "%d,", 1) == ReturnCode::Success
            && StringFormatter::Format(writer, "%d,", 2) == ReturnCode::Success
            && StringFormatter::Format(writer, "%d", 12345) == ReturnCode::InvalidLength
            && StringFormatter::Format(writer, "%d", 3) == ReturnCode::Success
            && String(writer.GetWrittenSpan()) == String("1,2,3");
    }(), "Format method failed for a writer used several times");

    static_assert([]{
        SpanWriter<char> writer{Span<char>()};
        return StringFormatter::Format(writer, "") == ReturnCode::Success
            && StringFormatter::Format(writer, "!") == ReturnCode::InvalidLength;
    }(), "Format method failed for a writer without room");

    static_assert(FailsToAdd<4>(ReturnCode::InvalidLength, "%d", 1234)
        && FailsToAdd<4>(ReturnCode::InvalidLength, "bcde") && FailsToAdd<4>(ReturnCode::InvalidLength, "%4d", 1),
        "Format method took a text that doesn't fit");
    static_assert(FailsToAdd<16>(ReturnCode::InvalidArgument, "%d %d", 1)
        && FailsToAdd<16>(ReturnCode::InvalidArgument, "100%"), "Format method took a specifier without an argument");
    static_assert(FailsToAdd<16>(ReturnCode::NotSupported, "b %q", 1) && FailsToAdd<16>(ReturnCode::NotSupported, "%8s", "b")
        && FailsToAdd<16>(ReturnCode::NotSupported, "%.10f", 1.0f) && FailsToAdd<16>(ReturnCode::NotSupported, "%d", 1.0f)
        && FailsToAdd<16>(ReturnCode::NotSupported, "%f", 1), "Format method took a specifier it doesn't support");
    static_assert(FailsToAdd<16>(ReturnCode::OutOfRange, "%.1f", 1e10f)
        && FailsToAdd<16>(ReturnCode::OutOfRange, "%.1f", std::numeric_limits<float>::quiet_NaN()),
        "Format method took a float it can't write");
    static_assert(FailsToAdd<16>(ReturnCode::NullArgument, "%s", static_cast<const char*>(nullptr)),
        "Format method took a null C string");

    // double
    static_assert(Adds<32>("a2.500000001", "%.9f", 2.500000001) && Adds<32>("a4.095000000", "%.9f", 4.095)
        && Adds<32>("a1234567.891000", "%f", 1234567.891) && Adds<32>("a0.0000001430511475", "%.16f", 1.2 / 8388608)
        && Adds<32>("a-01.234567891", "%+013.9f", -1.234567891), "Format method failed for a double");
    static_assert(Adds<32>("a0.1000000000000000056", "%.19f", 0.1) && Adds<32>("a0.0000000000000000001", "%.19f", 1e-19)
        && Adds<32>("a0.0000000000000000000", "%.19f", std::numeric_limits<double>::denorm_min())
        && FailsToAdd<32>(ReturnCode::NotSupported, "%.20f", 0.1), "Format method failed at a double's most digits");
    static_assert(Adds<32>("a18446744073709549568", "%.0f", 18446744073709549568.0)
        && FailsToAdd<32>(ReturnCode::OutOfRange, "%.0f", 18446744073709551616.0)
        && FailsToAdd<32>(ReturnCode::OutOfRange, "%.0f", std::numeric_limits<double>::infinity())
        && FailsToAdd<32>(ReturnCode::OutOfRange, "%.0f", std::numeric_limits<double>::quiet_NaN()),
        "Format method failed at a double's range");

    // Rounding goes by the value itself, which is just below its literal in each of these.
    static_assert(Adds<16>("a2.67", "%.2f", 2.675) && Adds<16>("a0.01", "%.2f", 0.015) && Adds<16>("a0.3", "%.1f", 0.35f)
        && Adds<16>("a0.00", "%.2f", 0.005f), "Format method rounded up a value below half");
    static_assert(Adds<16>("a0.13", "%.2f", 0.125) && Adds<16>("a-3", "%.0f", -2.5) && Adds<16>("a1.000000000", "%.9f", 0.9999999999)
        && Adds<16>("a0.064000003", "%.9f", 0.064000003f), "Format method failed to round");

    // The number of digits as an argument
    static_assert(Adds<32>("a2.500000001", "%.*f", 9, 2.500000001) && Adds<16>("a1.23", "%.*f", 2u, 1.234f)
        && Adds<16>("a3", "%.*f", uint8_t(0), 2.5), "Format method failed for a number of digits given as an argument");
    static_assert(Adds<32>("a1: 1.50 V, +002.5!", "%d: %.*f V, %+06.*f!", 1, 2, 1.5, int64_t(1), 2.5f)
        && Adds<16>("a4 * 1.5", "%d * %.1f", 4, 1.5f), "Format method took the wrong argument for the number of digits");
    static_assert(FailsToAdd<32>(ReturnCode::NotSupported, "%.*f", 20, 0.1) && FailsToAdd<32>(ReturnCode::NotSupported, "%.*f", 10, 0.1f)
        && FailsToAdd<32>(ReturnCode::NotSupported, "%.*f", -1, 0.1) && FailsToAdd<32>(ReturnCode::NotSupported, "%.*f", (1ull << 32) + 1, 0.1),
        "Format method took too many digits");
    static_assert(FailsToAdd<16>(ReturnCode::NotSupported, "%.*f", 1.5) && FailsToAdd<16>(ReturnCode::NotSupported, "%.*f", 2)
        && FailsToAdd<16>(ReturnCode::NotSupported, "%.*f", 2, 1) && FailsToAdd<16>(ReturnCode::InvalidArgument, "%.*f %.*f", 1, 1.5),
        "Format method took a specifier without both of its arguments");

    static_assert([]{
        Array<char, 16> buffer;
        return StringFormatter::Format(buffer, "%.2lf|%lf", 1.5, 2.0) == String("1.50|2.000000");
    }(), "A long float specifier failed");
}

}
