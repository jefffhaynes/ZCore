#pragma once

#include <stdint.h>
#include <zephyr/crypto/crypto.h>
#include "Device.h"
#include "ErrorConverter.h"
#include "IHash.h"
#include "ReturnCode.h"
#include "Span.h"

namespace ZCore
{

// An instance holds one computation at a time, as a session of the driver's, so give each thread its own. With no
// session left, Begin gives Busy. Some drivers free one only on the thread that began it, so finish or cancel it there.
class Hash : public Device, public IHash
{
public:
    enum class Algorithm : uint8_t
    {
        Sha224,
        Sha256,
        Sha384,
        Sha512
    };

    static constexpr uint32_t MaxDigestLength = 64;
    static constexpr uint32_t MaxBlockLength = 128;

    constexpr Hash(const struct device* device, Algorithm algorithm) : Device(device), _algorithm(algorithm)
    {
    }

    Hash(const Hash&) = delete;
    Hash& operator=(const Hash&) = delete;

    ~Hash() override
    {
        End();
    }

    constexpr Algorithm GetAlgorithm() const
    {
        return _algorithm;
    }

    constexpr uint32_t GetDigestLength() const override
    {
        return GetDigestLength(_algorithm);
    }

    constexpr uint32_t GetBlockLength() const override
    {
        return GetBlockLength(_algorithm);
    }

    static constexpr uint32_t GetDigestLength(Algorithm algorithm)
    {
        switch(algorithm)
        {
            case Algorithm::Sha224: return 28;
            case Algorithm::Sha256: return 32;
            case Algorithm::Sha384: return 48;
            default: return 64;
        }
    }

    static constexpr uint32_t GetBlockLength(Algorithm algorithm)
    {
        return algorithm == Algorithm::Sha224 || algorithm == Algorithm::Sha256 ? 64 : 128;
    }

    ReturnCode Begin() override
    {
        End();

        auto rc = FailIfNotReady();
        CHECK_RETURN_CODE(rc);

        _context = {};
        _context.flags = CAP_SEPARATE_IO_BUFS | CAP_SYNC_OPS;

        auto err = hash_begin_session(GetDevice(), &_context, ToZephyr(_algorithm));
        rc = err == -ENOSPC ? ReturnCode::Busy : ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        _begun = true;
        return ReturnCode::Success;
    }

    ReturnCode Update(Span<const uint8_t> data) override
    {
        return Run(data, nullptr, false);
    }

    ReturnCode Finish(Span<uint8_t> digest) override
    {
        if(digest.GetLength() != GetDigestLength())
        {
            return ReturnCode::InvalidLength;
        }

        return Finish(Span<const uint8_t>(), digest);
    }

    void Cancel() override
    {
        End();
    }

    // In one call to the driver, as some can't hash in parts. Those don't work with Hmac or Hkdf.
    ReturnCode Compute(Span<const uint8_t> data, Span<uint8_t> digest) override
    {
        if(digest.GetLength() != GetDigestLength())
        {
            return ReturnCode::InvalidLength;
        }

        auto rc = Begin();
        CHECK_RETURN_CODE(rc);

        return Finish(data, digest);
    }

private:
    // Some drivers refuse a null input, even one of no length.
    static constexpr uint8_t EmptyInput = 0;

    Algorithm _algorithm;
    struct hash_ctx _context = {};
    bool _begun = false;

    static constexpr hash_algo ToZephyr(Algorithm algorithm)
    {
        switch(algorithm)
        {
            case Algorithm::Sha224: return CRYPTO_HASH_ALGO_SHA224;
            case Algorithm::Sha256: return CRYPTO_HASH_ALGO_SHA256;
            case Algorithm::Sha384: return CRYPTO_HASH_ALGO_SHA384;
            default: return CRYPTO_HASH_ALGO_SHA512;
        }
    }

    ReturnCode Finish(Span<const uint8_t> data, Span<uint8_t> digest)
    {
        auto rc = Run(data, digest.GetData(), true);
        End();

        return rc;
    }

    ReturnCode Run(Span<const uint8_t> data, uint8_t* digest, bool finish)
    {
        if(!_begun)
        {
            return ReturnCode::InvalidState;
        }

        // The driver writes only the digest, but before 4.3 Zephyr's packet isn't const-correct.
        struct hash_pkt packet = {};
        packet.in_buf = const_cast<uint8_t*>(data.IsEmpty() ? &EmptyInput : data.GetData());
        packet.in_len = data.GetLength();
        packet.out_buf = digest;

        auto err = finish ? hash_compute(&_context, &packet) : hash_update(&_context, &packet);

        if(err < 0)
        {
            End();
        }

        return ErrorConverter::Convert(err);
    }

    void End()
    {
        if(_begun)
        {
            hash_free_session(GetDevice(), &_context);
            _begun = false;
        }
    }
};

}
