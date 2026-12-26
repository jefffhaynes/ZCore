#pragma once

#include <algorithm>
#include <limits>
#include <ranges>
#include <stdint.h>
#include <type_traits>

#include "Array.h"
#include "CoreString.h"
#include "ReturnCode.h"
#include "SpanWriter.h"

namespace ZCore
{

class StringFormatter
{
public:
    // Empty if the text doesn't fit or can't be formatted. The text isn't null-terminated.
    template<typename... Args>
    static constexpr String Format(Span<char> buffer, String format, Args... args)
    {
        if (buffer.IsEmpty())
        {
            return String();
        }

        SpanWriter<char> writer(buffer);
        auto rc = Format(writer, format, args...);

        return rc == ReturnCode::Success ? String(writer.GetWrittenSpan()) : String();
    }

    // After a failure the writer is where it was.
    template<typename... Args>
    static constexpr ReturnCode Format(SpanWriter<char>& writer, String format, Args... args)
    {
        auto attempt = writer;

        auto rc = WriteArguments(attempt, format, args...);
        CHECK_RETURN_CODE(rc);

        writer = attempt;

        return ReturnCode::Success;
    }

private:
    static constexpr uint32_t DefaultPrecision = 6;

    // More digits than any number can have, so using it fails.
    static constexpr uint32_t NoPrecision = std::numeric_limits<uint32_t>::max();

    // What opens a number's specifier: %[+][0][width]
    struct Layout
    {
        bool AlwaysSign;
        bool ZeroPad;
        uint32_t Width;
    };

    static constexpr ReturnCode WriteArguments(SpanWriter<char>& writer, Span<const char> format)
    {
        auto rc = WriteText(writer, format);
        CHECK_RETURN_CODE(rc);

        return format.IsEmpty() ? ReturnCode::Success : ReturnCode::InvalidArgument;
    }

    template<typename T, typename... Args>
    static constexpr ReturnCode WriteArguments(SpanWriter<char>& writer, Span<const char> format,
        T value, Args... args)
    {
        auto rc = WriteText(writer, format);
        CHECK_RETURN_CODE(rc);

        if (!TrySkip(format, '%'))
        {
            return ReturnCode::Success;
        }

        return WriteSpecifiers(writer, format, value, args...);
    }

    template<typename T, typename... Args>
    static constexpr ReturnCode WriteSpecifiers(SpanWriter<char>& writer, Span<const char> format,
        T value, Args... args)
    {
        auto rc = WriteArgument(writer, format, value);
        CHECK_RETURN_CODE(rc);

        return WriteArguments(writer, format, args...);
    }

    // An integer before a float may be the precision that %.*f takes.
    template<typename T, typename TNext, typename... Args>
        requires std::is_integral_v<T> && std::is_floating_point_v<TNext>
    static constexpr ReturnCode WriteSpecifiers(SpanWriter<char>& writer, Span<const char> format,
        T value, TNext next, Args... args)
    {
        if (!TakesPrecision(format))
        {
            auto rc = WriteArgument(writer, format, value);
            CHECK_RETURN_CODE(rc);

            return WriteArguments(writer, format, next, args...);
        }

        // A negative one becomes huge.
        auto precision = std::min<uint64_t>(static_cast<uint64_t>(value), NoPrecision);

        auto rc = WriteArgument(writer, format, next, static_cast<uint32_t>(precision));
        CHECK_RETURN_CODE(rc);

        return WriteArguments(writer, format, args...);
    }

    static constexpr bool TakesPrecision(Span<const char> format)
    {
        ReadLayout(format);

        return TrySkip(format, '.') && TrySkip(format, '*');
    }

    static constexpr ReturnCode WriteText(SpanWriter<char>& writer, Span<const char>& format)
    {
        while (true)
        {
            auto percent = format.IndexOf('%');
            auto text = format.Take(percent < 0 ? format.GetLength() : static_cast<uint32_t>(percent));

            auto rc = writer.Write(text);
            CHECK_RETURN_CODE(rc);

            format = format.Skip(text.GetLength());

            if (!format.TryCompare(1, '%'))
            {
                return ReturnCode::Success;
            }

            rc = writer.Write('%');
            CHECK_RETURN_CODE(rc);

            format = format.Skip(2);
        }
    }

    template<typename T>
    static constexpr ReturnCode WriteArgument(SpanWriter<char>& writer, Span<const char>& format, T value,
        uint32_t starPrecision = NoPrecision)
    {
        if constexpr (std::is_enum_v<T>)
        {
            return WriteArgument(writer, format, static_cast<std::underlying_type_t<T>>(value));
        }
        else if constexpr (std::is_same_v<T, char>)
        {
            return TrySkip(format, 'c') ? writer.Write(value) : ReturnCode::NotSupported;
        }
        else if constexpr (std::is_integral_v<T>)
        {
            using Bits = std::conditional_t<(sizeof(T) > sizeof(uint32_t)), uint64_t, uint32_t>;
            return WriteInteger(writer, format, static_cast<Bits>(value), std::is_signed_v<T>);
        }
        else if constexpr (std::is_floating_point_v<T>)
        {
            using Float = std::conditional_t<std::is_same_v<T, float>, float, double>;
            return WriteFloat(writer, format, static_cast<Float>(value), starPrecision);
        }
        else if constexpr (std::is_base_of_v<Span<const char>, T>)
        {
            return TrySkip(format, 's') ? writer.Write(value) : ReturnCode::NotSupported;
        }
        else if constexpr (std::is_same_v<T, const char*> || std::is_same_v<T, char*>)
        {
            if (value == nullptr)
            {
                return ReturnCode::NullArgument;
            }

            return TrySkip(format, 's') ? writer.Write(String::FromNullTerminated(value)) : ReturnCode::NotSupported;
        }
        else
        {
            return ReturnCode::NotSupported;
        }
    }

    // %[+][0][width][h, l, ll or z] then d, i, u or x. `bits` is the argument, sign-extended.
    template<typename TBits>
    static constexpr ReturnCode WriteInteger(SpanWriter<char>& writer, Span<const char>& format,
        TBits bits, bool isSigned)
    {
        auto layout = ReadLayout(format);
        auto isShort = TrySkip(format, 'h');

        // The argument's type gives its size, so these change nothing.
        while (TrySkip(format, 'l') || TrySkip(format, 'z'))
        {
        }

        if (TrySkip(format, 'd') || TrySkip(format, 'i'))
        {
            auto isNegative = isSigned && static_cast<std::make_signed_t<TBits>>(bits) < 0;
            auto magnitude = isNegative ? static_cast<TBits>(0 - bits) : bits;

            return WriteNumber(writer, layout, GetSign(layout, isNegative), magnitude, 10);
        }

        if (TrySkip(format, 'u'))
        {
            return WriteNumber(writer, layout, '\0', bits, 10);
        }

        if (TrySkip(format, 'x'))
        {
            return WriteNumber(writer, layout, '\0', isShort ? static_cast<TBits>(bits & 0xFFFF) : bits, 16);
        }

        return ReturnCode::NotSupported;
    }

    // %[+][0][width][.precision][l]f, or .* for `starPrecision`. The whole part and the fraction each
    // have to fit TBits.
    template<typename T, typename TBits = std::conditional_t<std::is_same_v<T, float>, uint32_t, uint64_t>>
    static constexpr ReturnCode WriteFloat(SpanWriter<char>& writer, Span<const char>& format, T value,
        uint32_t starPrecision)
    {
        auto layout = ReadLayout(format);
        auto precision = DefaultPrecision;

        if (TrySkip(format, '.'))
        {
            precision = TrySkip(format, '*') ? starPrecision : ReadNumber(format);
        }

        // The argument's type gives its size, so this changes nothing.
        TrySkip(format, 'l');

        if (!TrySkip(format, 'f') || precision > std::numeric_limits<TBits>::digits10)
        {
            return ReturnCode::NotSupported;
        }

        auto isNegative = value < 0;
        auto magnitude = isNegative ? -value : value;

        // The highest rounds up to a power of two here. NaN fails this too.
        if (!(magnitude < static_cast<T>(std::numeric_limits<TBits>::max())))
        {
            return ReturnCode::OutOfRange;
        }

        auto whole = static_cast<TBits>(magnitude);
        auto scaled = ScaleFraction<TBits>(magnitude - static_cast<T>(whole), precision);
        TBits scale = 1;

        for (uint32_t i = 0; i < precision; i++)
        {
            scale *= 10;
        }

        // The fraction rounded up to one.
        if (scaled == scale)
        {
            whole++;
            scaled = 0;
        }

        auto wholeDigits = CountDigits(whole, 10);
        auto pointAndFraction = precision == 0 ? 0 : 1 + precision;

        auto rc = WriteLead(writer, layout, GetSign(layout, isNegative), wholeDigits + pointAndFraction);
        CHECK_RETURN_CODE(rc);

        rc = WriteDigits(writer, whole, 10, wholeDigits);
        CHECK_RETURN_CODE(rc);

        if (precision == 0)
        {
            return ReturnCode::Success;
        }

        rc = writer.Write('.');
        CHECK_RETURN_CODE(rc);

        return WriteDigits(writer, scaled, 10, precision);
    }

    // A fraction times ten to the power of `precision`, rounded. It's worked out in integers, since
    // T would round each product.
    template<typename TBits, typename T>
    static constexpr TBits ScaleFraction(T fraction, uint32_t precision)
    {
        constexpr T TwoTo32 = 4294967296;

        // Every bit that can matter, the highest first.
        Array<uint32_t, sizeof(T) / 2> parts;

        for (auto& part : parts)
        {
            fraction *= TwoTo32;
            part = static_cast<uint32_t>(fraction);
            fraction -= static_cast<T>(part);
        }

        TBits scaled = 0;

        for (uint32_t i = 0; i < precision; i++)
        {
            uint32_t carry = 0;

            for (auto& part : std::views::reverse(parts))
            {
                auto product = static_cast<uint64_t>(part) * 10 + carry;
                part = static_cast<uint32_t>(product);
                carry = static_cast<uint32_t>(product >> 32);
            }

            scaled = scaled * 10 + carry;
        }

        auto isHalfOrMore = parts.template Get<0>() >= 1u << 31;

        return scaled + (isHalfOrMore ? 1 : 0);
    }

    template<typename TBits>
    static constexpr ReturnCode WriteNumber(SpanWriter<char>& writer, const Layout& layout, char sign,
        TBits value, uint32_t base)
    {
        auto digits = CountDigits(value, base);

        auto rc = WriteLead(writer, layout, sign, digits);
        CHECK_RETURN_CODE(rc);

        return WriteDigits(writer, value, base, digits);
    }

    // Zeros go after the sign, and spaces before it.
    static constexpr ReturnCode WriteLead(SpanWriter<char>& writer, const Layout& layout, char sign, uint32_t length)
    {
        auto hasSign = sign != '\0';
        auto used = length + (hasSign ? 1 : 0);
        auto padding = used < layout.Width ? layout.Width - used : 0;

        auto rc = WriteRepeated(writer, ' ', layout.ZeroPad ? 0 : padding);
        CHECK_RETURN_CODE(rc);

        if (hasSign)
        {
            rc = writer.Write(sign);
            CHECK_RETURN_CODE(rc);
        }

        return WriteRepeated(writer, '0', layout.ZeroPad ? padding : 0);
    }

    static constexpr ReturnCode WriteRepeated(SpanWriter<char>& writer, char character, uint32_t count)
    {
        for (uint32_t i = 0; i < count; i++)
        {
            auto rc = writer.Write(character);
            CHECK_RETURN_CODE(rc);
        }

        return ReturnCode::Success;
    }

    template<typename TBits>
    static constexpr ReturnCode WriteDigits(SpanWriter<char>& writer, TBits value, uint32_t base, uint32_t digits)
    {
        TBits place = 1;

        for (uint32_t i = 1; i < digits; i++)
        {
            place *= base;
        }

        for (; place > 0; place /= base)
        {
            auto digit = static_cast<uint32_t>(value / place % base);
            auto rc = writer.Write(static_cast<char>(digit < 10 ? '0' + digit : 'a' + digit - 10));
            CHECK_RETURN_CODE(rc);
        }

        return ReturnCode::Success;
    }

    template<typename TBits>
    static constexpr uint32_t CountDigits(TBits value, uint32_t base)
    {
        uint32_t digits = 1;

        for (; value >= base; value /= base)
        {
            digits++;
        }

        return digits;
    }

    static constexpr char GetSign(const Layout& layout, bool isNegative)
    {
        if (isNegative)
        {
            return '-';
        }

        return layout.AlwaysSign ? '+' : '\0';
    }

    static constexpr Layout ReadLayout(Span<const char>& format)
    {
        auto alwaysSign = TrySkip(format, '+');
        auto zeroPad = TrySkip(format, '0');
        auto width = ReadNumber(format);

        return { alwaysSign, zeroPad, width };
    }

    static constexpr bool TrySkip(Span<const char>& format, char character)
    {
        if (!format.TryCompare(0, character))
        {
            return false;
        }

        format = format.Skip(1);
        return true;
    }

    static constexpr uint32_t ReadNumber(Span<const char>& format)
    {
        uint32_t number = 0;
        char digit = '\0';

        while (format.TryGet(0, digit) && digit >= '0' && digit <= '9')
        {
            number = number * 10 + static_cast<uint32_t>(digit - '0');
            format = format.Skip(1);
        }

        return number;
    }
};

}
