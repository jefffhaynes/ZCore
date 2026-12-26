#pragma once

namespace ZCore
{

// Throttled keeps to a characteristic's cooldown and leaves out a value close to the last one sent. Force does neither.
enum class UpdateMode
{
    Throttled,
    Force
};

}
