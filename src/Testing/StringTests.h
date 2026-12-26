#pragma once

#include <type_traits>
#include "CoreString.h"
#include "Array.h"

namespace ZCore
{

namespace StringTests
{
    // Equality
    static_assert(String("Hello") == String("Hello"), "Equality operator failed");

    // Inequality
    static_assert(String("Hello") != String("World"), "Inequality operator failed");

    static_assert(String("Hello") == "Hello" && "Hello" == String("Hello"), "Equality operator failed for quoted text");
    static_assert(String("Hello") != "World" && "World" != String("Hello"), "Inequality operator failed for quoted text");
    static_assert(String("Hello") != "Hell" && String("Hell") != "Hello" && String() == "",
        "Equality operator failed for text of another length");

    // StartsWith
    static_assert(String("Hello").StartsWith(String("He")), "StartsWith method failed");
    static_assert(!String("Hello").StartsWith(String("World")), "StartsWith method failed");

    // IndexOf
    static_assert(String("Hello").IndexOf('l') == 2, "IndexOf method failed");
    static_assert(String("Hello").IndexOf('!') == -1, "IndexOf method failed");

    // LastIndexOf
    static_assert(String("Hello").LastIndexOf('l') == 3, "LastIndexOf method failed");
    static_assert(String("Hello").LastIndexOf('!') == -1, "LastIndexOf method failed");

    // Substring
    static_assert(String("Hello").Substring(2) == String("llo"), "Substring method failed");

    // FromNullTerminated
    static_assert(String::FromNullTerminated("Hello") == String("Hello"), "FromNullTerminated method failed");
    static_assert([]{
        Array<char, 6> data = {'H', 'e', 'l', 'l', 'o', '\0'};
        return String::FromNullTerminated(data.GetData()) == String("Hello");
    }(), "FromNullTerminated method failed");

    static_assert([]{
        String text("longer than what follows");
        text = "Hello";
        return text.GetLength() == 5 && text == String("Hello");
    }(), "Assigning quoted text kept its terminator");

    static_assert([]{
        char name[16] = "Hello";
        String text;
        text = name;
        return String(name) == "Hello" && text == "Hello" && text == name && String("") == String();
    }(), "A buffer's text kept what follows its terminator");

    static_assert([]{
        const char letters[] = { 'a', 'b', 'c' };
        String text;
        text = letters;
        return text.GetLength() == 3 && String(letters).GetLength() == 3;
    }(), "A full buffer lost its last character");

    static_assert(std::is_trivially_copyable_v<String>, "A String can't go in a queue");
}

namespace StringLiteralTests
{
    // constructors
    static_assert(StringLiteral("Hello") == String("Hello"), "Equality operator failed");

    static_assert([]{
        const char name[16] = "Hello";
        return StringLiteral(name).GetLength() == 5;
    }(), "A buffer's text kept what follows its terminator");

    // Equality
    static_assert(StringLiteral("Hello") == "Hello" && "Hello" == StringLiteral("Hello"),
        "Equality operator failed for quoted text");
    static_assert(StringLiteral("Hello") != "World" && "World" != StringLiteral("Hello"),
        "Inequality operator failed for quoted text");
    static_assert(String("Hello") == StringLiteral("Hello") && StringLiteral("Hello") == StringLiteral("Hello")
        && String("Hello") != StringLiteral("World") && StringLiteral("Hello") != StringLiteral("World"),
        "Equality operator failed between strings");
    static_assert(StringLiteral("Hello").Take(4) == StringLiteral("Hell"), "Equality operator failed for a Span");

    // string with termination
    static_assert([]{
        Array<char, 6> data = {'H', 'e', 'l', 'l', 'o', '\0'};
        StringLiteral literal(data);
        return literal == StringLiteral("Hello");
    }(), "Dangerous string failed");

    // dangerous string with no termination
    static_assert([]{
        Array<char, 5> data = {'H', 'e', 'l', 'l', 'o'};
        StringLiteral literal(data);
        return literal == StringLiteral("Hell");
    }(), "Dangerous string failed");
}

}
