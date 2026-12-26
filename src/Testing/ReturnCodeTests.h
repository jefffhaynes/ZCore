#pragma once

#include "ReturnCode.h"

namespace ZCore
{

namespace ReturnCodeTests
{
    constexpr ReturnCode UseMacro(ReturnCode rc)
    {
        CHECK_RETURN_CODE(rc);
        return ReturnCode::Success;
    }

    static_assert(UseMacro(ReturnCode::Success) == ReturnCode::Success,
                  "CHECK_RETURN_CODE should return Success when input is Success");

    static_assert(UseMacro(ReturnCode::Busy) == ReturnCode::Busy,
                  "CHECK_RETURN_CODE should propagate error codes");

    constexpr ReturnCode Count(int &calls, ReturnCode result)
    {
        calls++;
        return result;
    }

    constexpr ReturnCode CheckCall(int &calls, ReturnCode result)
    {
        CHECK_RETURN_CODE(Count(calls, result));
        return ReturnCode::NotFound;
    }

    constexpr bool CallsOnce(ReturnCode result, ReturnCode expected)
    {
        int calls = 0;
        return CheckCall(calls, result) == expected && calls == 1;
    }

    static_assert(CallsOnce(ReturnCode::Busy, ReturnCode::Busy));
    static_assert(CallsOnce(ReturnCode::Success, ReturnCode::NotFound));

    template <ReturnCode First, ReturnCode Second>
    constexpr ReturnCode FirstError()
    {
        return First != ReturnCode::Success ? First : Second;
    }

    constexpr ReturnCode CheckTemplateCall()
    {
        CHECK_RETURN_CODE(FirstError<ReturnCode::Success, ReturnCode::Busy>());
        return ReturnCode::Success;
    }

    static_assert(CheckTemplateCall() == ReturnCode::Busy);
}

}
