#pragma once

#include <stdint.h>

namespace ZCore
{

// How long a register's address is on the bus. The first of two bytes is the high one.
enum class I2CRegisterWidth : uint8_t
{
    OneByte,
    TwoBytes
};

}
