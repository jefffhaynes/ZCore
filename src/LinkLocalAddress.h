#pragma once

namespace ZCore
{

// What to do with a 169.254 address, which a device makes up when nothing gives it one.
enum class LinkLocalAddress
{
    Ignore,
    Accept
};

}
