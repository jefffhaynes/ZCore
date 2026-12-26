#pragma once

#include <stdint.h>
#include "Array.h"
#include "CryptographicOperations.h"
#include "IHash.h"
#include "ReturnCode.h"
#include "Span.h"

namespace ZCore
{

// HMAC (RFC 2104) over any IHash. It needs the hash to itself until Finish, or until it's destroyed: two at once on one
// hash can give a wrong MAC.
class Hmac
{
public:
    static constexpr uint32_t MaxBlockLength = 128;
    static constexpr uint32_t MaxDigestLength = 64;

    explicit constexpr Hmac(IHash& hash) : _hash(hash)
    {
    }

    Hmac(const Hmac&) = delete;
    Hmac& operator=(const Hmac&) = delete;

    constexpr ~Hmac()
    {
        End();
    }

    constexpr uint32_t GetDigestLength() const
    {
        return _hash.GetDigestLength();
    }

    constexpr ReturnCode Begin(Span<const uint8_t> key)
    {
        auto blockLength = _hash.GetBlockLength();

        if(blockLength > MaxBlockLength || _hash.GetDigestLength() > MaxDigestLength)
        {
            return ReturnCode::InvalidLength;
        }

        Array<uint8_t, MaxBlockLength> block;
        block.Fill(0);

        auto rc = key.GetLength() > blockLength
            ? _hash.Compute(key, block.Take(_hash.GetDigestLength()))
            : key.CopyTo(block.AsSpan());

        auto innerPad = block.Take(blockLength);
        auto outerPad = _outerPad.Take(blockLength);

        for(uint32_t i = 0; i < blockLength; i++)
        {
            uint8_t byte = 0;
            block.TryGet(i, byte);
            innerPad.TrySet(i, static_cast<uint8_t>(byte ^ 0x36));
            outerPad.TrySet(i, static_cast<uint8_t>(byte ^ 0x5c));
        }

        if(rc == ReturnCode::Success)
        {
            _begun = true;
            rc = _hash.Begin();
        }

        if(rc == ReturnCode::Success)
        {
            rc = _hash.Update(innerPad);
        }

        CryptographicOperations::ZeroMemory(block);

        if(rc != ReturnCode::Success)
        {
            End();
        }

        return rc;
    }

    constexpr ReturnCode Update(Span<const uint8_t> data)
    {
        return _hash.Update(data);
    }

    // If all of the driver's sessions are in use this can give Busy, and the MAC is lost.
    constexpr ReturnCode Finish(Span<uint8_t> mac)
    {
        auto digestLength = _hash.GetDigestLength();

        if(mac.GetLength() != digestLength)
        {
            return ReturnCode::InvalidLength;
        }

        Array<uint8_t, MaxDigestLength> innerDigest;
        auto digest = innerDigest.Take(digestLength);

        auto rc = _hash.Finish(digest);

        if(rc == ReturnCode::Success)
        {
            rc = _hash.Begin();
        }

        if(rc == ReturnCode::Success)
        {
            rc = _hash.Update(_outerPad.Take(_hash.GetBlockLength()));
        }

        if(rc == ReturnCode::Success)
        {
            rc = _hash.Update(digest);
        }

        if(rc == ReturnCode::Success)
        {
            rc = _hash.Finish(mac);
        }

        CryptographicOperations::ZeroMemory(innerDigest);
        End();
        return rc;
    }

    // In place of Finish, for a MAC that came with the data. InvalidData if it's not the right one.
    constexpr ReturnCode Verify(Span<const uint8_t> mac)
    {
        if(mac.GetLength() != _hash.GetDigestLength())
        {
            return ReturnCode::InvalidLength;
        }

        Array<uint8_t, MaxDigestLength> digest;
        auto expected = digest.Take(mac.GetLength());

        auto rc = Finish(expected);

        if(rc == ReturnCode::Success && !CryptographicOperations::FixedTimeEquals(expected, mac))
        {
            rc = ReturnCode::InvalidData;
        }

        CryptographicOperations::ZeroMemory(digest);
        return rc;
    }

    constexpr ReturnCode Compute(Span<const uint8_t> key, Span<const uint8_t> data, Span<uint8_t> mac)
    {
        if(mac.GetLength() != _hash.GetDigestLength())
        {
            return ReturnCode::InvalidLength;
        }

        auto rc = Begin(key);
        CHECK_RETURN_CODE(rc);

        rc = Update(data);
        CHECK_RETURN_CODE(rc);

        return Finish(mac);
    }

private:
    IHash& _hash;
    Array<uint8_t, MaxBlockLength> _outerPad;
    bool _begun = false;

    constexpr void End()
    {
        CryptographicOperations::ZeroMemory(_outerPad);

        if(_begun)
        {
            _hash.Cancel();
            _begun = false;
        }
    }
};

}
