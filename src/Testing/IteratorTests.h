#pragma once

#include <algorithm>
#include <iterator>
#include <numeric>
#include <ranges>
#include <span>
#include <utility>
#include "Array.h"
#include "CoreString.h"
#include "FixedSpan.h"
#include "Span.h"

namespace ZCore
{

static_assert(std::contiguous_iterator<Iterator<int>>);
static_assert(std::contiguous_iterator<ConstIterator<int>>);
static_assert(std::is_same_v<ConstIterator<int>, Iterator<const int>>);
static_assert(std::is_same_v<std::iterator_traits<Iterator<int>>::iterator_category, std::random_access_iterator_tag>);
static_assert(Iterator<int>() == Iterator<int>(), "Two iterators over nothing differ");

static_assert(std::ranges::contiguous_range<Span<int>>);
static_assert(std::ranges::contiguous_range<const Span<int>>);
static_assert(std::ranges::contiguous_range<Span<const int>>);
static_assert(std::ranges::contiguous_range<FixedSpan<int, 3>>);
static_assert(std::ranges::contiguous_range<const FixedSpan<int, 3>>);
static_assert(std::ranges::contiguous_range<Array<int, 3>>);
static_assert(std::ranges::contiguous_range<const Array<int, 3>>);
static_assert(std::ranges::contiguous_range<String>);
static_assert(std::ranges::contiguous_range<StringLiteral>);

static_assert(std::ranges::sized_range<Span<int>> && std::ranges::common_range<Span<int>>);
static_assert(std::ranges::sized_range<const Array<int, 3>> && std::ranges::common_range<const Array<int, 3>>);

static_assert(std::is_same_v<std::ranges::range_reference_t<Span<int>>, int&>);
static_assert(std::is_same_v<std::ranges::range_reference_t<const Span<int>>, const int&>,
    "A constant Span gave out elements that can be changed");
static_assert(std::is_same_v<std::ranges::range_reference_t<const Array<int, 3>>, const int&>,
    "A constant Array gave out elements that can be changed");

static_assert(std::ranges::borrowed_range<Span<int>> && std::ranges::view<Span<int>>);
static_assert(std::ranges::borrowed_range<FixedSpan<int, 3>> && std::ranges::view<FixedSpan<int, 3>>);
static_assert(std::ranges::borrowed_range<String> && std::ranges::view<String>);
static_assert(std::ranges::borrowed_range<StringLiteral> && std::ranges::view<StringLiteral>);
static_assert(!std::ranges::borrowed_range<Array<int, 3>> && !std::ranges::view<Array<int, 3>>,
    "An Array owns its elements, so an iterator into a temporary one would dangle");

static_assert([]() constexpr
{
    Array<int, 4> values = { 2, 4, 6, 8 };
    const Array<int, 4> constant = { 2, 4, 6, 9 };
    auto even = [](int value) { return value % 2 == 0; };

    return std::ranges::all_of(values, even) && std::ranges::all_of(values.AsSpan(), even)
        && std::ranges::all_of(values.AsFixedSpan(), even) && !std::ranges::all_of(constant, even)
        && std::ranges::any_of(constant.AsSpan(), even) && std::ranges::none_of(values.AsSpan().Take(0), even)
        && std::ranges::count_if(constant, even) == 3 && std::ranges::count(values, 6) == 1;
}(), "The standard's algorithms that test each element failed");

static_assert([]() constexpr
{
    Array<int, 5> values = { 5, 1, 4, 2, 3 };
    Array<int, 5> ascending = { 1, 2, 3, 4, 5 };
    Array<int, 5> descending = { 5, 4, 3, 2, 1 };
    auto span = values.AsSpan();

    std::ranges::sort(span);
    auto sorted = std::ranges::equal(values, ascending) && std::ranges::is_sorted(values)
        && std::ranges::binary_search(values, 4) && !std::ranges::binary_search(values, 6);

    std::ranges::reverse(values);

    return sorted && std::ranges::equal(span, descending) && *std::ranges::min_element(values) == 1
        && std::ranges::max(span) == 5;
}(), "The standard's algorithms that move elements failed");

static_assert([]() constexpr
{
    Array<int, 5> values = { 1, 2, 3, 4, 5 };
    Array<int, 3> copy;
    Array<int, 3> expected = { 3, 4, 5 };

    // From a temporary Span, which only a borrowed range may return an iterator into
    auto found = std::ranges::find(values.AsSpan().Skip(1), 4);
    std::ranges::copy(values.AsSpan().Skip(2), copy.begin());
    std::ranges::fill(values.AsSpan().Take(2), 9);

    return *found == 4 && *(found - 1) == 3 && copy.SequenceEquals(expected)
        && values.Get<0>() == 9 && values.Get<1>() == 9 && values.Get<2>() == 3
        && std::ranges::find(values, 7) == values.end()
        && std::ranges::find(values.AsSpan().Skip(1), 7) == values.end();
}(), "The standard's algorithms failed on a temporary Span");

static_assert([]() constexpr
{
    Array<int, 4> values = { 1, 2, 3, 4 };
    auto span = values.AsSpan();
    std::span<int> standard(span);
    std::span<const int> constant(std::as_const(values));
    int sum = 0;

    for(auto value : span | std::views::reverse | std::views::take(2))
    {
        sum = sum * 10 + value;
    }

    return standard.size() == 4 && standard.data() == values.GetData() && constant.back() == 4
        && std::ranges::size(span) == 4 && std::ranges::data(span) == values.GetData() && sum == 43;
}(), "A Span didn't pass as a std::span, or through the standard's views");

static_assert([]() constexpr
{
    Array<int, 4> values = { 4, 2, 3, 1 };

    std::sort(values.begin(), values.end());

    return std::find(values.begin(), values.end(), 3) - values.begin() == 2
        && std::accumulate(values.begin(), values.end(), 0) == 10
        && std::distance(values.begin(), values.end()) == 4;
}(), "The standard's algorithms that take a pair of iterators failed");

static_assert([]() constexpr
{
    String text("a=b\n");

    return std::ranges::count(text, '\n') == 1 && *std::ranges::find(String("a=b"), '=') == '='
        && std::ranges::equal(text.Take(3), String("a=b"));
}(), "The standard's algorithms failed on a String");

static_assert([]() constexpr
{
    Array<int, 3> values = { 1, 2, 3 };
    auto begin = values.begin();
    auto end = values.end();
    auto iterator = begin;

    auto atEnds = --iterator == begin && iterator-- == begin && iterator - 1 == begin && ++(iterator = end) == end
        && end + 1 == end && 1 + end == end;

    iterator = begin;
    iterator += 10;
    auto forwards = iterator == end;
    iterator -= 10;
    auto backwards = iterator == begin;
    iterator -= -10;
    auto forwardsAgain = iterator == end;
    iterator += -10;

    return atEnds && forwards && backwards && forwardsAgain && iterator == begin;
}(), "An iterator left the elements it's over");

static_assert([]() constexpr
{
    Array<int, 3> values = { 1, 2, 3 };
    auto begin = values.begin();
    auto end = values.end();
    auto iterator = begin;

    return end - begin == 3 && begin < end && end > begin && begin <= begin && *(begin + 2) == 3 && begin[1] == 2
        && *iterator++ == 1 && *iterator == 2 && *++iterator == 3 && *iterator-- == 3 && *--iterator == 1
        && *(end - 1) == 3 && end[-3] == 1;
}(), "Stepping an iterator or comparing two failed");

}
