#pragma once

namespace ZCore
{

template<typename TCallbackContext>
struct CallbackContainer
{
    constexpr CallbackContainer(void* context) : Context(context)
    {
    }

    constexpr CallbackContainer(void* context, const TCallbackContext& callbackContext) :
        CallbackContext(callbackContext), Context(context)
    {
    }

    CallbackContainer(const CallbackContainer&) = delete;
    CallbackContainer& operator=(const CallbackContainer&) = delete;
    CallbackContainer(CallbackContainer&&) = delete;
    CallbackContainer& operator=(CallbackContainer&&) = delete;

    TCallbackContext CallbackContext = {};
    void* Context;
};

}
