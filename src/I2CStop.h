#pragma once

namespace ZCore
{

// Whether a transfer ends with a stop, or leaves the bus held for the next one.
enum class I2CStop
{
    Send,
    Omit
};

}
