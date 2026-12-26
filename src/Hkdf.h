#pragma once

#include <stdint.h>
#include <type_traits>
#include "Array.h"
#include "CryptographicOperations.h"
#include "Hmac.h"
#include "IHash.h"
#include "ReturnCode.h"
#include "Span.h"

namespace ZCore
{

// HKDF (RFC 5869) over any IHash.
class Hkdf
{
public:
    explicit constexpr Hkdf(IHash& hash) : _hash(hash)
    {
    }

    constexpr ReturnCode Extract(Span<const uint8_t> salt, Span<const uint8_t> ikm, Span<uint8_t> prk)
    {
        return Hmac(_hash).Compute(salt, ikm, prk);
    }

    constexpr ReturnCode Expand(Span<const uint8_t> prk, Span<const uint8_t> info, Span<uint8_t> okm)
    {
        auto digestLength = _hash.GetDigestLength();

        if(prk.GetLength() != digestLength || okm.GetLength() > 255 * digestLength)
        {
            return ReturnCode::InvalidLength;
        }

        // The first part of the output would be written over what the next is made from. Pointers to different arrays
        // can't be compared in a constant expression.
        if(!std::is_constant_evaluated() && okm.GetLength() > digestLength && (okm.Overlaps(prk) || okm.Overlaps(info)))
        {
            return ReturnCode::InvalidArgument;
        }

        Array<uint8_t, Hmac::MaxDigestLength> block;
        auto previous = block.Take(0);
        auto rc = ReturnCode::Success;

        for(uint8_t counter = 1; !okm.IsEmpty() && rc == ReturnCode::Success; counter++)
        {
            Hmac hmac(_hash);
            Array<uint8_t, 1> count = {counter};

            rc = hmac.Begin(prk);

            if(rc == ReturnCode::Success)
            {
                rc = hmac.Update(previous);
            }

            if(rc == ReturnCode::Success)
            {
                rc = hmac.Update(info);
            }

            if(rc == ReturnCode::Success)
            {
                rc = hmac.Update(count);
            }

            if(rc == ReturnCode::Success)
            {
                rc = hmac.Finish(block.Take(digestLength));
            }

            if(rc == ReturnCode::Success)
            {
                auto part = okm.Take(digestLength);
                rc = block.Take(part.GetLength()).CopyTo(part);
                okm = okm.Skip(part.GetLength());
                previous = block.Take(digestLength);
            }
        }

        CryptographicOperations::ZeroMemory(block);
        return rc;
    }

    constexpr ReturnCode DeriveKey(Span<const uint8_t> ikm, Span<const uint8_t> salt, Span<const uint8_t> info,
        Span<uint8_t> okm)
    {
        Array<uint8_t, Hmac::MaxDigestLength> prk;
        auto key = prk.Take(_hash.GetDigestLength());

        auto rc = Extract(salt, ikm, key);

        if(rc == ReturnCode::Success)
        {
            rc = Expand(key, info, okm);
        }

        CryptographicOperations::ZeroMemory(prk);
        return rc;
    }

private:
    IHash& _hash;
};

}
