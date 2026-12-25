#pragma once

#include "IgnorableReturnCode.h"

namespace IgnorableReturnCodeTests
{
    constexpr IgnorableReturnCode Fail()
    {
        return ReturnCode::Busy;
    }

    // Callers that do look at one treat it as a ReturnCode.
    constexpr ReturnCode PassOn(IgnorableReturnCode result)
    {
        auto rc = result;
        CHECK_RETURN_CODE(rc);

        rc = ReturnCode::NotFound;
        return rc;
    }

    static_assert(Fail() == ReturnCode::Busy);
    static_assert(PassOn(Fail()) == ReturnCode::Busy);
    static_assert(PassOn(ReturnCode::Success) == ReturnCode::NotFound);
}
