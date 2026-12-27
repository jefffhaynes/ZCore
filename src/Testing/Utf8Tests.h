#pragma once

#include "Array.h"
#include "CoreString.h"
#include "Utf8.h"

namespace ZCore
{

namespace Utf8Tests
{
    template<typename... TBytes>
    constexpr bool IsValid(TBytes... bytes)
    {
        const Array<uint8_t, sizeof...(bytes)> text = { static_cast<uint8_t>(bytes)... };
        return Utf8::IsValid(text);
    }

    static_assert(Utf8::IsValid("") && Utf8::IsValid(String()) && Utf8::IsValid(Span<const uint8_t>()),
        "Empty text failed");
    static_assert(Utf8::IsValid("Hello") && Utf8::IsValid("Tab\tand line\r\n"), "ASCII failed");
    static_assert(Utf8::IsValid("Größe, こんにちは, 😀") && Utf8::IsValid(StringLiteral("Größe")),
        "Text in other languages failed");
    static_assert(!Utf8::IsValid("Gr\xF6\xDF" "e"), "Latin-1 passed");

    static_assert([]{
        char name[8] = "Gr\xC3\xB6";
        return Utf8::IsValid(name) && Utf8::IsValid(Span<char>(name)) && !Utf8::IsValid(String(name).Take(3));
    }(), "A buffer failed");

    // The first and last character of each length, and those either side of the surrogates.
    static_assert(IsValid(0x00) && IsValid(0x7F), "A character of one byte failed");
    static_assert(IsValid(0xC2, 0x80) && IsValid(0xDF, 0xBF), "A character of two bytes failed");
    static_assert(IsValid(0xE0, 0xA0, 0x80) && IsValid(0xEF, 0xBF, 0xBF), "A character of three bytes failed");
    static_assert(IsValid(0xED, 0x9F, 0xBF) && IsValid(0xEE, 0x80, 0x80),
        "A character next to the surrogates failed");
    static_assert(IsValid(0xF0, 0x90, 0x80, 0x80) && IsValid(0xF4, 0x8F, 0xBF, 0xBF),
        "A character of four bytes failed");

    static_assert(!IsValid(0xC0, 0x80) && !IsValid(0xC1, 0xBF), "One byte's character passed in two");
    static_assert(!IsValid(0xE0, 0x80, 0x80) && !IsValid(0xE0, 0x9F, 0xBF), "Two bytes' character passed in three");
    static_assert(!IsValid(0xF0, 0x80, 0x80, 0x80) && !IsValid(0xF0, 0x8F, 0xBF, 0xBF),
        "Three bytes' character passed in four");
    static_assert(!IsValid(0xED, 0xA0, 0x80) && !IsValid(0xED, 0xBF, 0xBF), "A surrogate passed");
    static_assert(!IsValid(0xF4, 0x90, 0x80, 0x80) && !IsValid(0xF5, 0x80, 0x80, 0x80),
        "A character above U+10FFFF passed");
    static_assert(!IsValid(0xF8, 0x88, 0x80, 0x80, 0x80) && !IsValid(0xFE) && !IsValid(0xFF),
        "A byte that's never used passed");

    static_assert(!IsValid(0x80) && !IsValid(0xBF) && !IsValid('a', 0x80),
        "A character without its first byte passed");
    static_assert(!IsValid(0xC2, 0x80, 0x80), "A byte too many passed");
    static_assert(!IsValid(0xC2) && !IsValid(0xE1, 0x80) && !IsValid(0xF1, 0x80, 0x80),
        "A character cut short passed");
    static_assert(!IsValid(0xC2, 'a') && !IsValid(0xE1, 0x80, 'a') && !IsValid(0xF1, 0x80, 0x80, 'a')
        && !IsValid(0xE1, 0xC2, 0x80), "A character that another interrupts passed");
}

}
