#pragma once

#include <cstdint>

namespace ZCore
{

enum class GpioDirection : uint8_t
{
    In,
    Out,
    OutLow,
    OutHigh,
    OutInactive,
    OutActive,
    Disconnected
};

}
