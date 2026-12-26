#pragma once

#include <compare>
#include <cstddef>
#include <stdint.h>
// For the iterator tags and range opt-ins. <iterator> and <ranges> have them too, but bring in the streams.
#include <span>
#include <type_traits>

namespace ZCore
{

// A step past either end stops at that end, which is that of the span the iterator came from. So a loop from
// `data.Take(3).begin()` to `data.end()` never finishes.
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

    // A random access iterator has to have this.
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

}
