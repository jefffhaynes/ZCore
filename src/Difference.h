#pragma once

#include <type_traits>
#include <utility>

namespace ZCore
{

template<typename T>
struct DifferenceType
{
    using Type = decltype(std::declval<const T&>() - std::declval<const T&>());
};

// Narrow integers would give int.
template<typename T> requires std::is_arithmetic_v<T>
struct DifferenceType<T>
{
    using Type = T;
};

// What taking one T from another gives, which for a Temperature is a TemperatureDelta.
template<typename T>
using Difference = typename DifferenceType<T>::Type;

}
