#include <zephyr/ztest.h>

#include "EventHandler.h"

// Subscribing a method goes through a void*, which the compiler can't evaluate, so these run rather
// than being static_asserts like the tests in src/Testing/EventHandlerTests.h.

namespace
{
    struct First
    {
        int Value = 0;
    };

    struct Second
    {
        int Value = 0;

        ReturnCode OnValue(int value)
        {
            Value = value;
            return ReturnCode::Success;
        }
    };

    // Second isn't at the start of this, so a call that took the subscriber for a Second would write
    // over First.
    struct Subscriber : First, Second
    {
        int Doubled = 0;

        ReturnCode OnDoubled(int value)
        {
            Doubled = value * 2;
            return ReturnCode::Success;
        }

        ReturnCode OnEither(int value)
        {
            return OnDoubled(value);
        }

        ReturnCode OnEither(const char*)
        {
            return ReturnCode::NotSupported;
        }
    };

    template<typename T>
    concept HasOnDoubled = requires(EventHandler<int> event, T* subscriber)
    {
        event.Subscribe<Subscriber, &Subscriber::OnDoubled>(subscriber);
    };

    static_assert(HasOnDoubled<Subscriber>);
    static_assert(!HasOnDoubled<First>, "an event took an object that doesn't have the method");
    static_assert(!HasOnDoubled<void>, "an event took an object of unknown type");

    ReturnCode Count(int, void* context)
    {
        (*static_cast<uint32_t*>(context))++;
        return ReturnCode::Success;
    }
}

ZTEST_SUITE(event_handler, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(event_handler, test_calls_a_method)
{
    EventHandler<int> event;
    Subscriber subscriber;
    zassert_equal(event.Subscribe<&Subscriber::OnDoubled>(&subscriber), ReturnCode::Success);

    zassert_equal(event.Invoke(5), ReturnCode::Success);
    zassert_equal(subscriber.Doubled, 10);
}

ZTEST(event_handler, test_calls_a_method_of_a_second_base)
{
    EventHandler<int> event;
    Subscriber subscriber;
    zassert_equal(event.Subscribe<&Subscriber::OnValue>(&subscriber), ReturnCode::Success);

    zassert_equal(event.Invoke(5), ReturnCode::Success);
    zassert_equal(subscriber.Second::Value, 5);
    zassert_equal(subscriber.First::Value, 0, "called on the wrong part of the subscriber");
}

ZTEST(event_handler, test_calls_a_method_of_a_second_base_by_its_type)
{
    EventHandler<int> event;
    Subscriber subscriber;
    auto rc = event.Subscribe<Second, &Second::OnValue>(&subscriber);
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(event.Invoke(5), ReturnCode::Success);
    zassert_equal(subscriber.Second::Value, 5);
    zassert_equal(subscriber.First::Value, 0, "called on the wrong part of the subscriber");
}

ZTEST(event_handler, test_picks_an_overload_by_the_events_arguments)
{
    EventHandler<int> event;
    Subscriber subscriber;
    auto rc = event.Subscribe<Subscriber, &Subscriber::OnEither>(&subscriber);
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(event.Invoke(5), ReturnCode::Success);
    zassert_equal(subscriber.Doubled, 10);
}

ZTEST(event_handler, test_delegate_calls_a_method)
{
    EventHandler<int> event;
    EventHandlerDelegate<int> delegate(event);
    Subscriber subscriber;
    zassert_equal(delegate.Subscribe<&Subscriber::OnValue>(&subscriber), ReturnCode::Success);
    auto rc = delegate.Subscribe<Subscriber, &Subscriber::OnDoubled>(&subscriber);
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(event.Invoke(5), ReturnCode::Success);
    zassert_equal(subscriber.Second::Value, 5);
    zassert_equal(subscriber.Doubled, 10);
}

ZTEST(event_handler, test_full_event_refuses_another_and_still_calls_the_rest)
{
    EventHandler<int> event;
    uint32_t calls = 0;

    for(uint32_t i = 0; i < event.MaxCallbackCount; i++)
    {
        zassert_equal(event.Subscribe(Count, &calls), ReturnCode::Success);
    }

    zassert_equal(event.Subscribe(Count, &calls), ReturnCode::OutOfMemory);

    zassert_equal(event.Invoke(5), ReturnCode::Success);
    zassert_equal(calls, event.MaxCallbackCount);
}
