#pragma once

#include <string_view>
#include "Span.h"
#include "Array.h"

namespace ZCore
{

class String : public Span<const char>
{
public:
    constexpr String() : Span("", 0)
    {
    }

    // The text up to its terminator, or all of it if there's none.
    template<uint32_t N>
    constexpr String(const char (&string)[N]) : Span(string, GetTextLength(string, N))
    {
    }

    constexpr String(const Span<const char>& other) : Span(other)
    {
    }

    constexpr String(const Span<char>& other) : Span(other)
    {
    }

    // Delete constructors that accept pointer types
    template <typename T, typename = typename std::enable_if<std::is_pointer<T>::value>::type>
    String(T) = delete;

    // Without this, Span's own would take the terminator too.
    template<uint32_t N>
    constexpr String& operator=(const char (&string)[N])
    {
        return *this = String(string);
    }

    // An overload for StringLiteral would make quoted text ambiguous.
    constexpr bool operator==(const String& other) const
    {
        return other.SequenceEquals(*this);
    }

    static constexpr String FromNullTerminated(const char* string)
    {
        return String(string, GetStringLength(string));
    }

    operator Span<const uint8_t>() const
    {
        return Span<const uint8_t>(reinterpret_cast<const uint8_t*>(GetData()), GetLength());
    }

    constexpr bool StartsWith(const String& other) const
    {
        auto substring = Take(other.GetLength());
        return substring.SequenceEquals(other);
    }
    
    constexpr String Substring(uint32_t start) const
    {
        return Span::Skip(start);
    }

protected:
    constexpr String(const char* string, uint32_t length) : Span(string, length)
    {
    }

    // Always inline, so that the compiler works it out for quoted text.
    [[gnu::always_inline]] static constexpr uint32_t GetTextLength(const char* text, uint32_t length)
    {
        auto* end = std::char_traits<char>::find(text, length, '\0');
        return end == nullptr ? length : static_cast<uint32_t>(end - text);
    }

    static uint32_t constexpr GetStringLength(Span<char> string)
    {
        auto index = string.IndexOf('\0');
        return index == -1 ? string.GetLength() - 1 : index;
    }

    static uint32_t constexpr GetStringLength(const char* string)
    {
        uint32_t length = 0;
        while(string[length] != '\0')
        {
            length++;
        }

        return length;
    }
};

class StringLiteral : public String
{
public:
    constexpr StringLiteral() : String("", 0)
    {
    }

    template<uint32_t Length>
    constexpr StringLiteral(const char (&string)[Length]) : String(string)
    {
    }

    template<uint32_t Length>
    constexpr StringLiteral(Array<char, Length>& data) : String(data.GetData(), GetStringLength(data))
    {
        if(data.AsSpan().IndexOf('\0') == -1)
        {
            data.template Set<Length - 1>(0);
        }
    }
};

}

// Neither kind of string owns its characters.
template<>
inline constexpr bool std::ranges::enable_borrowed_range<ZCore::String> = true;

template<>
inline constexpr bool std::ranges::enable_view<ZCore::String> = true;

template<>
inline constexpr bool std::ranges::enable_borrowed_range<ZCore::StringLiteral> = true;

template<>
inline constexpr bool std::ranges::enable_view<ZCore::StringLiteral> = true;
