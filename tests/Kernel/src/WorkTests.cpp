#include <optional>
#include <zephyr/kernel.h>
#include <zephyr/version.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "Thread.h"
#include "Work.h"

using namespace ZCore;

namespace
{
    constexpr TimeSpan RunTime = TimeSpan::FromMilliseconds(100);
    constexpr TimeSpan HalfRunTime = TimeSpan::FromMilliseconds(50);
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(1);

    WorkQueue<2048> queue;

    struct SlowWorker
    {
        uint32_t Starts = 0;
        uint32_t Finishes = 0;

        ReturnCode OnWork()
        {
            Starts++;
            Clock::Sleep(RunTime);
            Finishes++;
            return ReturnCode::Success;
        }
    };

    void* StartQueue()
    {
        zassert_equal(queue.Start(), ReturnCode::Success);
        return nullptr;
    }
}

ZTEST_SUITE(work, nullptr, StartQueue, nullptr, nullptr, nullptr);

ZTEST(work, test_a_queue_that_is_started_again_carries_on)
{
    SlowWorker worker;
    Work work(&queue);
    zassert_equal(work.Worker.Subscribe<&SlowWorker::OnWork>(&worker), ReturnCode::Success);

    zassert_equal(work.Run(), ReturnCode::Success);
    Clock::Sleep(HalfRunTime);
    zassert_equal(queue.Start(), ReturnCode::Success);

    zassert_equal(work.Flush(), ReturnCode::Success);
    zassert_equal(worker.Starts, 1);
    zassert_equal(worker.Finishes, 1);
}

ZTEST(work, test_a_cancel_waits_for_a_run_that_has_started)
{
    SlowWorker worker;
    Work work(&queue);
    zassert_equal(work.Worker.Subscribe<&SlowWorker::OnWork>(&worker), ReturnCode::Success);

    for(uint32_t run : { 1, 2 })
    {
        zassert_equal(work.Run(), ReturnCode::Success);
        Clock::Sleep(HalfRunTime);
        zassert_equal(worker.Starts, run);
        zassert_equal(worker.Finishes, run - 1);

        zassert_equal(work.CancelSync(), ReturnCode::Success);
        zassert_equal(worker.Finishes, run, "didn't wait");
    }
}

ZTEST(work, test_a_cancel_drops_a_run_that_has_not_started)
{
    SlowWorker blocker;
    SlowWorker worker;
    Work first(&queue);
    Work second(&queue);
    zassert_equal(first.Worker.Subscribe<&SlowWorker::OnWork>(&blocker), ReturnCode::Success);
    zassert_equal(second.Worker.Subscribe<&SlowWorker::OnWork>(&worker), ReturnCode::Success);

    zassert_equal(first.Run(), ReturnCode::Success);
    zassert_equal(second.Run(), ReturnCode::Success);
    Clock::Sleep(HalfRunTime);

    zassert_equal(second.CancelSync(), ReturnCode::Success);
    zassert_equal(first.Flush(), ReturnCode::Success);
    Clock::Sleep(HalfRunTime);
    zassert_equal(blocker.Finishes, 1);
    zassert_equal(worker.Starts, 0, "ran after it was cancelled");

    zassert_equal(second.Run(), ReturnCode::Success);
    zassert_equal(second.Flush(), ReturnCode::Success);
    zassert_equal(worker.Finishes, 1);
}

ZTEST(work, test_a_destructor_waits_for_a_run_that_has_started)
{
    SlowWorker worker;
    std::optional<Work> work(std::in_place, &queue);
    zassert_equal(work->Worker.Subscribe<&SlowWorker::OnWork>(&worker), ReturnCode::Success);

    zassert_equal(work->Run(), ReturnCode::Success);
    Clock::Sleep(HalfRunTime);
    zassert_equal(worker.Starts, 1);

    work.reset();
    zassert_equal(worker.Finishes, 1, "destroyed while it ran");
}

ZTEST(work, test_one_that_has_not_run_can_be_cancelled)
{
    SlowWorker worker;
    Work work(&queue);
    zassert_equal(work.Worker.Subscribe<&SlowWorker::OnWork>(&worker), ReturnCode::Success);

    zassert_equal(work.Cancel(), ReturnCode::Success);
    zassert_equal(work.CancelSync(), ReturnCode::Success);
    zassert_equal(work.Flush(), ReturnCode::Success);
    zassert_equal(worker.Starts, 0);

    zassert_equal(work.Run(), ReturnCode::Success);
    zassert_equal(work.Flush(), ReturnCode::Success);
    zassert_equal(worker.Finishes, 1);
}

// Before 4.5, Zephyr only wakes one of the threads that wait for the same work.
#if ZEPHYR_VERSION_CODE >= ZEPHYR_VERSION(4, 5, 0)
ZTEST(work, test_two_threads_can_cancel_at_once)
{
    static SlowWorker worker;
    static Work work(&queue);
    zassert_equal(work.Worker.Subscribe<&SlowWorker::OnWork>(&worker), ReturnCode::Success);

    zassert_equal(work.Run(), ReturnCode::Success);
    Clock::Sleep(HalfRunTime);

    auto cancel = []() { return work.CancelSync(); };
    static Thread<1024> first(cancel);
    static Thread<1024> second(cancel);
    zassert_equal(first.Start(), ReturnCode::Success);
    zassert_equal(second.Start(), ReturnCode::Success);

    zassert_equal(first.Join(Patience), ReturnCode::Success);
    zassert_equal(second.Join(Patience), ReturnCode::Success);
    zassert_equal(worker.Finishes, 1);

    zassert_equal(work.Run(), ReturnCode::Success);
    zassert_equal(work.Flush(), ReturnCode::Success);
    zassert_equal(worker.Finishes, 2, "didn't run again");
}
#endif
