#pragma once

#include <utility>
#include "MemoryMarshal.h"
#include "BinaryPrimitives.h"

template<typename T>
class SpanReader
{
    template <typename U>
    static constexpr bool IsBytes = std::is_same_v<std::remove_const_t<U>, uint8_t>;

public:
    constexpr SpanReader(Span<T> span, Endianness endianness = Endianness::LittleEndian)
        : _span(span), _offset(0), _endianness(endianness)
    {
    }

    constexpr Span<T> ReadSpan(uint32_t length)
    {
        auto span = GetRemainingSpan().Take(length);
        _offset += span.GetLength();
        return span;
    }

    template <typename U = T, Arithmetic TValue>
    constexpr std::enable_if_t<IsBytes<U>, ReturnCode> Read(TValue& value)
    {
        auto rc = BinaryPrimitives::Read(GetRemainingSpan(), value, _endianness);
        CHECK_RETURN_CODE(rc);

        _offset += sizeof(TValue);

        return ReturnCode::Success;
    }

    template <typename U = T, Enum TValue>
    constexpr std::enable_if_t<IsBytes<U>, ReturnCode> Read(TValue& value)
    {
        std::underlying_type_t<TValue> underlying;
        auto rc = Read(underlying);
        CHECK_RETURN_CODE(rc);

        value = static_cast<TValue>(underlying);
        return ReturnCode::Success;
    }

    constexpr ReturnCode Read(Span<uint8_t> data)
    {
        auto length = data.GetLength();
        auto remaining = GetRemainingSpan();

        if (remaining.GetLength() < length)
        {
            return ReturnCode::InvalidLength;
        }

        auto rc = remaining.Take(length).CopyTo(data);
        CHECK_RETURN_CODE(rc);

        _offset += length;

        return ReturnCode::Success;
    }

    // Several values, one after another, as one step: all of them are read, or nothing
    // is consumed. Values before the first that isn't there are assigned even so.
    template<typename... TValues>
        requires (sizeof...(TValues) >= 2)
    constexpr ReturnCode Read(TValues&&... values)
    {
        auto start = _offset;
        auto rc = ReturnCode::Success;
        (void) (((rc = Read(std::forward<TValues>(values))) == ReturnCode::Success) && ...);

        if (rc != ReturnCode::Success)
        {
            _offset = start;
        }

        return rc;
    }

    constexpr ReturnCode ReadString(Span<char> data)
    {
        auto remaining = GetRemainingSpan();
        auto terminator = remaining.IndexOf(0);

        if (terminator < 0 || static_cast<uint32_t>(terminator) >= data.GetLength())
        {
            return ReturnCode::InvalidLength;
        }

        auto length = static_cast<uint32_t>(terminator) + 1;

        auto rc = remaining.Take(length).template CopyTo<char>(data,
            [](std::remove_const_t<T> value) { return static_cast<char>(value); });
        CHECK_RETURN_CODE(rc);

        _offset += length;

        return ReturnCode::Success;
    }

    // What hasn't been read yet, which stays unread.
    constexpr Span<T> GetRemainingSpan()
    {
        return _span.Skip(_offset);
    }

    // How many are left to read.
    constexpr uint32_t GetRemaining() const
    {
        return _span.GetLength() - _offset;
    }

private:
    Span<T> _span;
    uint32_t _offset;
    Endianness _endianness;
};