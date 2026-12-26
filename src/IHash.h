#pragma once

#include <stdint.h>
#include "ReturnCode.h"
#include "Span.h"

namespace ZCore
{

// An instance holds one computation at a time: Begin, Update for each part, Finish. Begin drops one left open.
class IHash
{
public:
    virtual constexpr ~IHash() = default;

    virtual constexpr uint32_t GetDigestLength() const = 0;

    virtual constexpr uint32_t GetBlockLength() const = 0;

    virtual constexpr ReturnCode Begin() = 0;

    virtual constexpr ReturnCode Update(Span<const uint8_t> data) = 0;

    // `digest` must be exactly GetDigestLength() long.
    virtual constexpr ReturnCode Finish(Span<uint8_t> digest) = 0;

    // Drops a computation left open, for a hash whose computation holds something others need, such as a driver's session.
    virtual constexpr void Cancel()
    {
    }

    virtual constexpr ReturnCode Compute(Span<const uint8_t> data, Span<uint8_t> digest)
    {
        if(digest.GetLength() != GetDigestLength())
        {
            return ReturnCode::InvalidLength;
        }

        auto rc = Begin();
        CHECK_RETURN_CODE(rc);

        rc = Update(data);
        CHECK_RETURN_CODE(rc);

        return Finish(digest);
    }
};

}
