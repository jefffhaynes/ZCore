#pragma once

#include "StringFormatter.h"
#include "ErrorConverter.h"
#include "IgnorableReturnCode.h"
#include "Array.h"
#include "SpanWriter.h"
#include "DebugColor.h"

#if defined(CONFIG_USE_SEGGER_RTT)
#include <SEGGER_RTT.h>
#include "DebugColors.h"
#endif

#include <stdio.h>
#include <algorithm>

// #pragma GCC push_options
// #pragma GCC optimize ("O0")

class Debug
{
    // Above Write, which needs its deduced return type.
    template <typename Tuple, std::size_t... I>
    static auto forward_except_last(std::index_sequence<I...>, Tuple&& tuple) {
        return std::forward_as_tuple(std::get<I>(std::forward<Tuple>(tuple))...);
    }

public:
    // An app that defines ZCORE_DEBUG_SILENT (a shipping build, say) gets no
    // debug output at all: every write returns before any formatting. RTT
    // itself is untouched, so RealTimeTransfer keeps working.
#if defined(ZCORE_DEBUG_SILENT)
    static constexpr bool IsSilent = true;
#else
    static constexpr bool IsSilent = false;
#endif

    // With arguments, the text can be up to 256 characters, and StringFormatter's failures are returned.
    template<typename... Args>
    static constexpr IgnorableReturnCode Write(String message, Args... args)
    {
        if constexpr (IsSilent)
        {
            return ReturnCode::Success;
        }
        else if constexpr (sizeof...(args) == 0)
        {
            return WriteImpl(message);
        }
        else // (constexpr)
        {
            auto tuple = std::forward_as_tuple(args...);

            // get last arg
            auto last = std::get<sizeof...(args) - 1>(tuple);

            // check if last arg is a DebugColor
            if constexpr (std::is_same_v<DebugColor, std::decay_t<decltype(last)>>)
            {
                auto rc = SetColor(last);
                CHECK_RETURN_CODE(rc);

                auto allExceptLast = forward_except_last(
                    std::make_index_sequence<sizeof...(Args) - 1>{}, tuple);

                rc = std::apply([&](auto&&... args){ return Write(message, args...); }, allExceptLast);

                // Whatever became of the message, so its color doesn't run on into what follows.
                return GetFirstFailure(rc, ResetColor());
            }
            else // (constexpr)
            {
                Array<char, 256> buffer;
                SpanWriter<char> writer(buffer);

                auto rc = StringFormatter::Format(writer, message, args...);
                CHECK_RETURN_CODE(rc);

                return WriteImpl(writer.GetWrittenSpan());
            }
        }
    }

    // Ends the line even if its text can't be formatted.
    template<typename... Args>
    static constexpr IgnorableReturnCode WriteLine(String line, Args... args)
    {
        auto rc = Write(line, args...);

        return GetFirstFailure(rc, WriteLine());
    }

    static constexpr IgnorableReturnCode WriteLine()
    {
        return Write("\r\n");
    }

    static constexpr IgnorableReturnCode WriteIfError(ReturnCode code)
    {
        if (code == ReturnCode::Success)
        {
            return code;
        }

        return WriteLine("Error: %s", GetErrorMessage(code).GetData(), DebugColor::BrightRed);
    }

    // Leaves out a value that can't be formatted, such as NaN, and returns why after the rest.
    template<typename T>
    static constexpr IgnorableReturnCode WriteData(Span<T> data)
    {
        ReturnCode result = Write("Data: ");

        for(auto& value : data)
        {
            if constexpr (std::is_same_v<std::remove_const_t<T>, uint8_t> || std::is_same_v<std::remove_const_t<T>, int8_t>)
            {
                result = GetFirstFailure(result, Write("0x%02hx ", static_cast<int>(value)));
            }
            else if constexpr (std::is_same_v<std::remove_const_t<T>, uint16_t> || std::is_same_v<std::remove_const_t<T>, int16_t>)
            {
                result = GetFirstFailure(result, Write("%05d ", static_cast<int>(value)));
            }
            else if constexpr (std::is_same_v<std::remove_const_t<T>, float>)
            {
                result = GetFirstFailure(result, Write("%.2f, ", static_cast<float>(value)));
            }
            else
            {
                return ReturnCode::NotSupported;
            }
        }

        return GetFirstFailure(result, WriteLine());
    }

    static constexpr IgnorableReturnCode Clear()
    {
#if defined(CONFIG_USE_SEGGER_RTT)
        return Write(RTT_CTRL_CLEAR);
#else
        return ReturnCode::Success;
#endif
    }

    static constexpr IgnorableReturnCode SetColor(DebugColor color)
    {
        auto code = GetColorCode(color);
        return Write(code);
    }

    static constexpr IgnorableReturnCode ResetColor()
    {
#if defined(CONFIG_USE_SEGGER_RTT)
        return Write(RTT_CTRL_RESET);
#else
        return ReturnCode::Success;
#endif
    }

    static constexpr StringLiteral GetErrorMessage(ReturnCode code)
    {
        switch(code)
        {
            case ReturnCode::InvalidOperation: return "Invalid op";
            case ReturnCode::NotFound: return "Not found";
            case ReturnCode::NotSupported: return "Not supported";
            case ReturnCode::NotImplemented: return "Not implemented";
            case ReturnCode::InvalidArgument: return "Invalid argument";
            case ReturnCode::OutOfRange: return "Out of range";
            case ReturnCode::NullArgument: return "Null argument";
            case ReturnCode::InvalidLength: return "Invalid length";
            case ReturnCode::InvalidData: return "Invalid data";
            case ReturnCode::InvalidState: return "Invalid state";
            case ReturnCode::OutOfMemory: return "Out of memory";
            case ReturnCode::Timeout: return "Timeout";
            case ReturnCode::Busy: return "Busy";
            case ReturnCode::IoError: return "I/O error";
            case ReturnCode::NoSpace: return "No space left";
            case ReturnCode::Disconnected: return "Disconnected";
            case ReturnCode::Success: return StringLiteral();
        }

        return StringLiteral();
    }
    
private:
    static const uint32_t Channel = 0;

    static constexpr ReturnCode GetFirstFailure(ReturnCode first, ReturnCode second)
    {
        return first == ReturnCode::Success ? second : first;
    }

    static ReturnCode WriteImpl(Span<const char> data)
    {
        // print to UART console
        // auto err = printf("%.*s", data.GetLength(), data.GetData());
        // auto rc = ErrorConverter::Convert(err);
        // CHECK_RETURN_CODE(rc);

#if defined(CONFIG_USE_SEGGER_RTT)
        // print to RTT
        auto err = SEGGER_RTT_Write(Channel, data.GetData(), data.GetLength());
        return ErrorConverter::Convert(err);
#else
        return ReturnCode::Success;
#endif
    }

    static constexpr StringLiteral GetColorCode(DebugColor color)
    {
#if defined(CONFIG_USE_SEGGER_RTT)
        switch(color)
        {
            case DebugColor::Black: return DebugColors::Black;
            case DebugColor::Red: return DebugColors::Red;
            case DebugColor::Green: return DebugColors::Green;
            case DebugColor::Yellow: return DebugColors::Yellow;
            case DebugColor::Blue: return DebugColors::Blue;
            case DebugColor::Magenta: return DebugColors::Magenta;
            case DebugColor::Cyan: return DebugColors::Cyan;
            case DebugColor::White: return DebugColors::White;
            case DebugColor::BrightBlack: return DebugColors::BrightBlack;
            case DebugColor::BrightRed: return DebugColors::BrightRed;
            case DebugColor::BrightGreen: return DebugColors::BrightGreen;
            case DebugColor::BrightYellow: return DebugColors::BrightYellow;
            case DebugColor::BrightBlue: return DebugColors::BrightBlue;
            case DebugColor::BrightMagenta: return DebugColors::BrightMagenta;
            case DebugColor::BrightCyan: return DebugColors::BrightCyan;
            case DebugColor::BrightWhite: return DebugColors::BrightWhite;
            default: return StringLiteral();
        }
#endif

        return StringLiteral();
    }
};

// #pragma GCC pop_options