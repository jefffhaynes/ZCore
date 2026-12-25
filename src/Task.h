#pragma once

#include "Atomic.h"
#include "Event.h"
#include "Pool.h"
#include "InterruptControl.h"

class TaskState 
{
public:
    TaskState() 
    {
    }

    // Threads wait on this object's own event, so completing a copy would wake none of them.
    TaskState(const TaskState&) = delete;
    TaskState& operator=(const TaskState&) = delete;

    void Reset() 
    {
        _complete.Store(false);
        _event.Clear(CompletionBit);
    }

    void SetComplete(ReturnCode code) 
    {
        _code = code;
        _complete.Store(true);
        
        if (InterruptControl::IsIsr()) 
        {
            _event.Post(CompletionBit);
        } 
        else 
        {
            _event.Set(CompletionBit);
        }
    }

    bool IsComplete() const 
    {
        return _complete.Load();
    }

    ReturnCode Await() 
    {
        if (!_complete.Load()) 
        {
            auto rc = _event.Wait(false, CompletionBit);
            CHECK_RETURN_CODE(rc);
        }

        return _code;
    }

    ReturnCode Await(TimeSpan timeout)
    {
        if (!_complete.Load()) 
        {
            auto rc = _event.Wait(false, CompletionBit, timeout);
            CHECK_RETURN_CODE(rc);
        }

        return _code;
    }

private:
    static constexpr uint32_t CompletionBit = 1 << 0;

    Event _event;
    Atomic<bool> _complete = false;
    ReturnCode _code;
};

template <uint32_t MaxOperations>
class TaskCompletionSource;

using TaskStateHandle = PoolItemHandle<TaskState>;


class Task
{
public:
    Task() = default;
    explicit Task(TaskStateHandle&& handle) : _handle(std::move(handle))
    {
    }

    Task(ReturnCode code) : _code(code)
    {
    }

    ReturnCode Await()
    {
        if (!_handle.IsValid()) 
        {
            // born completed
            return _code;
        }

        return _handle.Get().Await();
    }

    bool IsComplete()
    {
        if (!_handle.IsValid()) 
        {
            // born completed
            return true;
        }

        return _handle.Get().IsComplete();
    }

private:
    ReturnCode _code = ReturnCode::Success;
    TaskStateHandle _handle;
};

template <uint32_t MaxOperations = 4>
class TaskCompletionSource 
{
public:
    // `task` is for the caller to wait on, and `handle` for the operation to complete it with. The state they
    // share isn't reused until both have gone, so a task can be dropped before its operation completes.
    ReturnCode GetTask(Task& task, TaskStateHandle& handle) 
    {
        auto rc = _ops.Acquire(handle);
        CHECK_RETURN_CODE(rc);

        handle.Get().Reset();

        task = Task(handle.Share());

        return ReturnCode::Success;
    }

private:
    Pool<TaskState, MaxOperations> _ops;
};
