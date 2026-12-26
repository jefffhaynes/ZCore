#pragma once

#include <zephyr/kernel.h>
#include "EventHandler.h"
#include "ErrorConverter.h"
#include "CallbackContainer.h"
#include "Debug.h"
#include "WorkQueue.h"

namespace ZCore
{

class Work
{
public:
    constexpr Work() : Work(nullptr)
    {
    }

    constexpr explicit Work(WorkQueueBase* queue) : _container(this, { .handler = OnWork }), _queue(queue)
    {
    }

    Work(const Work&) = delete;
    Work& operator=(const Work&) = delete;
    Work(Work&&) = delete;
    Work& operator=(Work&&) = delete;

    // Waits for a run that has started, so a handler can't destroy its own work.
    ~Work()
    {
        auto rc = CancelSync();
        Debug::WriteIfError(rc);
    }

    // Needn't be called: the constructor has done everything.
    constexpr ReturnCode Initialize()
    {
        return ReturnCode::Success;
    }

    ReturnCode Run()
    {
        if(_queue != nullptr)
        {
            return _queue->Submit(_container.CallbackContext);
        }

        auto err = k_work_submit(&_container.CallbackContext);
        return ErrorConverter::Convert(err);
    }

    bool IsQueueStarted() const
    {
        return _queue == nullptr || _queue->IsStarted();
    }

    // Unlike CancelSync, this doesn't wait for a run that has started, so the work queue itself can call it.
    ReturnCode Cancel()
    {
        k_work_cancel(&_container.CallbackContext);
        return ReturnCode::Success;
    }

    // Before Zephyr 4.5, only one thread at a time: with two, one can wait forever.
    ReturnCode CancelSync()
    {
        k_work_sync sync = {};
        k_work_cancel_sync(&_container.CallbackContext, &sync);
        return ReturnCode::Success;
    }

    // Not from the queue it runs on.
    ReturnCode Flush()
    {
        k_work_sync sync = {};
        k_work_flush(&_container.CallbackContext, &sync);
        return ReturnCode::Success;
    }

    EventHandler<> Worker;

private:
    CallbackContainer<k_work> _container;
    WorkQueueBase* _queue;

    void OnWork()
    {
        auto rc = Worker.Invoke();
        Debug::WriteIfError(rc);
    }

    static void OnWork(k_work* work)
    {
        // this is crappy but we don't have a choice b/c linux bros think they're super clever
        auto container = CONTAINER_OF(work, CallbackContainer<k_work>, CallbackContext);
        static_cast<Work*>(container->Context)->OnWork();
    }
};

}
