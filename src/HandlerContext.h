#pragma once

namespace ZCore
{

// Where an event's handlers run. In an interrupt, they can't wait, sleep or take a Mutex.
enum class HandlerContext
{
    Interrupt,
    SystemWorkQueue
};

}
