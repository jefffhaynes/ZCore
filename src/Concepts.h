#pragma once

#include <type_traits>

namespace ZCore
{

template<typename T>
concept Arithmetic = std::is_arithmetic_v<T>;

template<typename T>
concept Enum = std::is_enum_v<T>;

// Derived isn't viewable as Base: a pointer would step by the base's size, into the middle of an element.
template<typename TFrom, typename TTo>
concept ViewableAs = std::is_convertible_v<TFrom(*)[], TTo(*)[]>;

}
