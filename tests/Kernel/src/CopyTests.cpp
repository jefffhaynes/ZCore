#include <type_traits>
#include "ReturnCode.h"
#include "Button.h"
#include "CriticalSection.h"
#include "Deleter.h"
#include "Event.h"
#include "Gpio.h"
#include "GpioInterrupt.h"
#include "InterruptLock.h"
#include "Lock.h"
#include "Mutex.h"
#include "Semaphore.h"
#include "Thread.h"
#include "ThreadWatchdog.h"
#include "Timer.h"
#include "Uart.h"
#include "Watchdog.h"
#include "Work.h"
#include "WorkQueue.h"

using namespace ZCore;

// The kernel, a driver or a callback holds a pointer to each of these, or its destructor undoes something once.
namespace
{
    template<typename T>
    constexpr bool StaysInPlace =
        !std::is_copy_constructible_v<T> && !std::is_copy_assignable_v<T> &&
        !std::is_move_constructible_v<T> && !std::is_move_assignable_v<T>;

    static_assert(StaysInPlace<Event>);
    static_assert(StaysInPlace<Mutex>);
    static_assert(StaysInPlace<Semaphore>);
    static_assert(StaysInPlace<Thread<1024>>);
    static_assert(StaysInPlace<ThreadWatchdog::Channel>);
    static_assert(StaysInPlace<Timer>);
    static_assert(StaysInPlace<Work>);
    static_assert(StaysInPlace<WorkQueue<1024>>);

    static_assert(StaysInPlace<CriticalSection>);
    static_assert(StaysInPlace<InterruptLock>);
    static_assert(StaysInPlace<Lock>);
    static_assert(StaysInPlace<Deleter<int>>);

    static_assert(StaysInPlace<Button>);
    static_assert(StaysInPlace<GpioInterrupt>);
    static_assert(StaysInPlace<Uart<>>);
    static_assert(StaysInPlace<Watchdog>);

    // A copy would configure the pin again.
    static_assert(StaysInPlace<Gpio>);
}
