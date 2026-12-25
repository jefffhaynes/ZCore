#pragma once

#include <type_traits>

template<typename T>
concept Arithmetic = std::is_arithmetic_v<T>;

template<typename T>
concept Enum = std::is_enum_v<T>;

// Whether TFrom's elements can be viewed as TTo's: the same type, or that type made const. A pointer to a
// class converts to its base's as well, but it would step by the base's size, into the middle of an element.
template<typename TFrom, typename TTo>
concept ViewableAs = std::is_convertible_v<TFrom(*)[], TTo(*)[]>;
