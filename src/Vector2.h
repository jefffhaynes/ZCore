#pragma once

#include <cmath>
#include <concepts>
#include "Difference.h"
#include "VectorScalar.h"

namespace ZCore
{

template<typename T>
class Vector2
{
public:
    constexpr Vector2(T x, T y) : X(x), Y(y)
    {
    }

    constexpr Vector2()
    {
    }

    T X = { };
    T Y = { };

    constexpr bool operator==(const Vector2& other) const
    {
        return X == other.X && Y == other.Y;
    }

    constexpr Vector2 operator+(const Vector2& other) const
    {
        return { X + other.X, Y + other.Y };
    }

    constexpr auto operator-(const Vector2& other) const
    {
        return Vector2<Difference<T>>{ X - other.X, Y - other.Y };
    }

    template<typename TDelta> requires (!std::same_as<TDelta, T> && std::same_as<TDelta, Difference<T>>)
    constexpr Vector2 operator+(const Vector2<TDelta>& delta) const
    {
        return { X + delta.X, Y + delta.Y };
    }

    template<typename TDelta> requires (!std::same_as<TDelta, T> && std::same_as<TDelta, Difference<T>>)
    constexpr Vector2 operator-(const Vector2<TDelta>& delta) const
    {
        return { X - delta.X, Y - delta.Y };
    }

    using Scalar = typename VectorScalar<T>::Type;

    constexpr Vector2 operator*(Scalar value) const
    {
        return { X * value, Y * value };
    }

    constexpr Vector2 operator/(Scalar value) const
    {
        return { X / value, Y / value };
    }

    // Integer vectors don't scale by fractions.
    template<std::floating_point S> requires std::integral<T>
    Vector2 operator*(S value) const = delete;

    template<std::floating_point S> requires std::integral<T>
    Vector2 operator/(S value) const = delete;

    static const Vector2<T> Zero;
};

template<typename T>
constexpr Vector2<T> Vector2<T>::Zero = Vector2<T>();

}
