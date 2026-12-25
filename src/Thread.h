#pragma once

#include <zephyr/kernel.h>
#include "TimeSpan.h"
#include "ErrorConverter.h"
#include "TimeHelper.h"
#include "Aligned.h"
#include <tuple>


template<uint32_t StackSize = 0, typename... Args>
class Thread
{
typedef ReturnCode (*ThreadEntryPoint)(Args... args);

public:
    static constexpr int DefaultPriority = K_PRIO_PREEMPT(7);

    // Zephyr's priority: the lower runs first, and below 0 is cooperative.
    Thread(ThreadEntryPoint entryPoint, int priority = DefaultPriority) : _entryPoint(entryPoint), _priority(priority)
    {
    }

    // Its thread runs on the stack in this object.
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;
    Thread(Thread&&) = delete;
    Thread& operator=(Thread&&) = delete;

    // Ends the thread where it is if it's still running, as its stack is about to go. Join first if it may be
    // holding a lock, or has work to finish. A Thread that's a local of main() goes when main() returns.
    ~Thread()
    {
        if(_started)
        {
            k_thread_abort(&_thread);
        }
    }

    // InvalidState if the thread is still running. It can be started again once it has finished.
    ReturnCode Start(Args... args)
    {
        if(_started && k_thread_join(&_thread, TimeHelper::NoWait()) != 0)
        {
            return ReturnCode::InvalidState;
        }

        // Before it's created, since it can run, and be joined, before that returns.
        _started = true;
        _result = ReturnCode::Success;
        _args = std::forward_as_tuple(args...);

        auto id = k_thread_create(&_thread, 
            _stack.Value, K_THREAD_STACK_SIZEOF(_stack.Value), 
            EntryPoint, this, nullptr, nullptr, 
            _priority, 0, TimeHelper::NoWait());

        return id == nullptr ? ReturnCode::InvalidOperation : ReturnCode::Success;
    }

    // Waits for the thread to finish and gives what its entry point returned. InvalidState if it was never
    // started.
    ReturnCode Join()
    {
        return Join(TimeHelper::Forever());
    }

    // Timeout if it's still running by then.
    ReturnCode Join(TimeSpan timeout)
    {
        return Join(TimeHelper::ToTimeout(timeout));
    }

    static void Sleep(TimeSpan duration)
    {
        k_sleep(TimeHelper::ToTimeout(duration));
    }

private:
    Aligned<z_thread_stack_element[Z_KERNEL_STACK_SIZE_ADJUST(StackSize)], Z_KERNEL_STACK_OBJ_ALIGN> _stack;

    ThreadEntryPoint _entryPoint;
    int _priority;
    std::tuple<Args...> _args;

    struct k_thread _thread;
    bool _started = false;
    ReturnCode _result = ReturnCode::Success;

    static_assert(sizeof...(Args) < 3);

    void EntryPoint()
    {
        if constexpr (sizeof...(Args) == 0)
        {
            _result = _entryPoint();
        }
        else if constexpr (sizeof...(Args) == 1)
        {
            _result = _entryPoint(std::get<0>(_args));
        }
        else if constexpr (sizeof...(Args) == 2)
        {
            _result = _entryPoint(std::get<0>(_args), std::get<1>(_args));
        }
    }

    static void EntryPoint(void* context, void* unused1, void* unused2)
    {
        auto* thread = static_cast<Thread*>(context);
        thread->EntryPoint();
    }

    ReturnCode Join(k_timeout_t timeout)
    {
        if(!_started)
        {
            return ReturnCode::InvalidState;
        }

        auto err = k_thread_join(&_thread, timeout);
        return err == 0 ? _result : ErrorConverter::ConvertWait(err);
    }
};