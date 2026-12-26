#pragma once

#include <atomic>
#include <type_traits>
#include "ReturnCode.h"
#include "Array.h"
#include "CriticalSection.h"
#include "Debug.h"

namespace ZCore
{

// Not a template, so that an app has one copy of it.
class EventHandlerBase
{
protected:
    static void ReportFull()
    {
        Debug::WriteLine("Event full: raise ZCORE_EVENT_SUBSCRIBERS", DebugColor::BrightRed);
    }
};


template<typename ...Args>
class EventHandler : EventHandlerBase
{
public:
    typedef ReturnCode (*EventHandlerCallback)(Args... args, void* context);

    // An app that doesn't use the Zephyr module can define ZCORE_EVENT_SUBSCRIBERS for all of its sources.
#if defined(ZCORE_EVENT_SUBSCRIBERS)
    static constexpr uint32_t MaxCallbackCount = ZCORE_EVENT_SUBSCRIBERS;
#elif defined(CONFIG_ZCORE_EVENT_SUBSCRIBERS)
    static constexpr uint32_t MaxCallbackCount = CONFIG_ZCORE_EVENT_SUBSCRIBERS;
#else
    static constexpr uint32_t MaxCallbackCount = 4;
#endif
    
    constexpr EventHandler()
    {
    }

    // Nothing unsubscribes, so whatever `context` points to has to outlive this.
    constexpr ReturnCode Subscribe(EventHandlerCallback callback, void* context = nullptr)
    {
        if(std::is_constant_evaluated())
        {
            return Add(callback, context);
        }

        auto rc = AddLocked(callback, context);

        // Reported here as well as returned, since a constructor that subscribes can't return it.
        if(rc != ReturnCode::Success)
        {
            ReportFull();
        }

        return rc;
    }

    template<auto Handler, typename T>
    constexpr ReturnCode Subscribe(T* subscriber)
    {
        static_assert(std::is_invocable_r_v<ReturnCode, decltype(Handler), T&, Args...>,
            "The handler must be a method of the subscriber that takes the event's arguments and returns ReturnCode");

        // The context goes back to the T* it came from, so the method can belong to any of T's base classes.
        return Subscribe([](Args... args, void* context)
            {
                return (static_cast<T*>(context)->*Handler)(args...);
            }, static_cast<void*>(subscriber));
    }

    // For an overloaded method, which can't be picked without the subscriber's type.
    template<typename T, ReturnCode (T::*Handler)(Args...)>
    constexpr ReturnCode Subscribe(T* subscriber)
    {
        return Subscribe<Handler>(subscriber);
    }

    constexpr ReturnCode Invoke(Args... args)
    {   
        for(auto& entry : _callbacks)
        {
            if(entry.callback != nullptr)
            {
                auto rc = entry.callback(args..., entry.context);
                CHECK_RETURN_CODE(rc);
            }
        }

        return ReturnCode::Success;
    }

    constexpr bool HasSubscribers() const
    {
        // NOTE if we ever add Unsuscribe, this won't work!
        return _callbacks[0].callback != nullptr;
    }

private:
    struct CallbackEntry
    {
        EventHandlerCallback callback;
        void* context;
    };

    Array<CallbackEntry, MaxCallbackCount> _callbacks = {};

    constexpr ReturnCode Add(EventHandlerCallback callback, void* context)
    {
        for(auto& entry : _callbacks)
        {
            if(entry.callback == nullptr)
            {
                // Set before the callback, as another core can invoke the handler at any point here.
                entry.context = context;

                if(!std::is_constant_evaluated())
                {
                    std::atomic_thread_fence(std::memory_order_release);
                }

                entry.callback = callback;
                return ReturnCode::Success;
            }
        }

        return ReturnCode::OutOfMemory;
    }

    // Two threads subscribing at once could otherwise take the same entry.
    ReturnCode AddLocked(EventHandlerCallback callback, void* context)
    {
        CriticalSection criticalSection;
        return Add(callback, context);
    }
};


template<typename ...Args>
class EventHandlerDelegate
{
public:
    constexpr EventHandlerDelegate(EventHandler<Args...>& handler) : 
        _handler(handler)
    {
    }

    constexpr ReturnCode Subscribe(typename EventHandler<Args...>::EventHandlerCallback callback, 
        void* context = nullptr)
    {
        return _handler.Subscribe(callback, context);
    }
    
    template<auto Handler, typename T>
    constexpr ReturnCode Subscribe(T* subscriber)
    {
        return _handler.template Subscribe<Handler>(subscriber);
    }

    template<typename T, ReturnCode (T::*Handler)(Args...)>
    constexpr ReturnCode Subscribe(T* subscriber)
    {
        return _handler.template Subscribe<Handler>(subscriber);
    }

private:
    EventHandler<Args...>& _handler;
};

}
