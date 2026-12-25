#pragma once

#include <compare>
#include <cstddef>
#include <stdint.h>
// For the iterator tags, and the range opt-ins that the span types specialize. <iterator>
// and <ranges> are where the standard puts them, but both bring in the streams, about a
// tenth of a second for every file that includes this one. <span> needs them for
// std::span, and adds nothing to what Span.h includes already.
#include <span>
#include <type_traits>

// An iterator over a run of elements, which it never leaves: a step past either end stops
// at that end. It's a contiguous iterator, so the standard's algorithms and ranges take a
// Span, a FixedSpan or an Array as they take a std::span.
//
// The end it stops at is that of the span it came from. An iterator from `data.Take(3)`
// never gets to `data.end()`, so a loop or an algorithm given those two doesn't finish.
// One from `data.Skip(3)` does get there, as the two spans end in the same place.
template<typename T>
class Iterator
{
public:
    using value_type = std::remove_cv_t<T>;
    using difference_type = std::ptrdiff_t;
    using pointer = T*;
    using reference = T&;
    using iterator_category = std::random_access_iterator_tag;
    using iterator_concept = std::contiguous_iterator_tag;

    constexpr Iterator() = default;

    // At `index` of the `length` elements at `data`, or at their end if there are fewer.
    constexpr Iterator(T* data, uint32_t length = 0, uint32_t index = 0)
        : _begin(data), _data(data + (index < length ? index : length)), _end(data + length)
    {
    }

    constexpr Iterator& operator++()
    {
        if (_data != _end)
        {
            _data++;
        }

        return *this;
    }

    constexpr Iterator operator++(int)
    {
        auto before = *this;
        ++*this;
        return before;
    }

    constexpr Iterator& operator--()
    {
        if (_data != _begin)
        {
            _data--;
        }

        return *this;
    }

    constexpr Iterator operator--(int)
    {
        auto before = *this;
        --*this;
        return before;
    }

    constexpr Iterator& operator+=(difference_type offset)
    {
        auto toBegin = _begin - _data;
        auto toEnd = _end - _data;
        _data += offset < toBegin ? toBegin : (offset > toEnd ? toEnd : offset);
        return *this;
    }

    constexpr Iterator& operator-=(difference_type offset)
    {
        auto fromBegin = _data - _begin;
        auto fromEnd = _data - _end;
        _data -= offset > fromBegin ? fromBegin : (offset < fromEnd ? fromEnd : offset);
        return *this;
    }

    friend constexpr Iterator operator+(Iterator iterator, difference_type offset)
    {
        iterator += offset;
        return iterator;
    }

    friend constexpr Iterator operator+(difference_type offset, Iterator iterator)
    {
        iterator += offset;
        return iterator;
    }

    friend constexpr Iterator operator-(Iterator iterator, difference_type offset)
    {
        iterator -= offset;
        return iterator;
    }

    friend constexpr difference_type operator-(const Iterator& lhs, const Iterator& rhs)
    {
        return lhs._data - rhs._data;
    }

    constexpr bool operator==(const Iterator& rhs) const
    {
        return _data == rhs._data;
    }

    constexpr std::strong_ordering operator<=>(const Iterator& rhs) const
    {
        return _data <=> rhs._data;
    }

    constexpr T& operator*() const
    {
        return *_data;
    }

    constexpr T* operator->() const
    {
        return _data;
    }

    // A random access iterator has to have this. The step is held to the run like any
    // other.
    constexpr T& operator[](difference_type offset) const
    {
        return *(*this + offset);
    }

private:
    T* _begin = nullptr;
    T* _data = nullptr;
    T* _end = nullptr;
};

template<typename T>
using ConstIterator = Iterator<const T>;
