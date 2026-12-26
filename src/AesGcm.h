#pragma once

#include <stdint.h>
#include <zephyr/crypto/crypto.h>
#include "Array.h"
#include "CryptographicOperations.h"
#include "Device.h"
#include "ErrorConverter.h"
#include "FixedSpan.h"
#include "ReturnCode.h"
#include "Span.h"

#if !defined(CONFIG_CRYPTO)
#error "AesGcm needs CONFIG_CRYPTO"
#endif

namespace ZCore
{

// AES-GCM (NIST SP 800-38D) through Zephyr's crypto API, with 96-bit nonces and 128-bit tags.
//
// A nonce must never repeat under one key: two messages sealed with the same one give away the XOR of their
// plaintexts, and enough to forge tags.
class AesGcm : public Device
{
public:
    static constexpr uint32_t NonceLength = 12;
    static constexpr uint32_t TagLength = 16;

    using Nonce = FixedSpan<const uint8_t, NonceLength>;

    explicit AesGcm(const struct device* device) : Device(device)
    {
    }

    AesGcm(const AesGcm&) = delete;
    AesGcm& operator=(const AesGcm&) = delete;

    ~AesGcm()
    {
        ClearKey();
    }

    ReturnCode SetKey(Span<const uint8_t> key)
    {
        ClearKey();

        if(key.GetLength() != 16 && key.GetLength() != 24 && key.GetLength() != 32)
        {
            return ReturnCode::InvalidLength;
        }

        _keyLength = key.GetLength();
        return key.CopyTo(_key);
    }

    void ClearKey()
    {
        CryptographicOperations::ZeroMemory(_key);
        _keyLength = 0;
    }

    // `ciphertext` may be `plaintext` itself. NotSupported if the driver can't seal in place.
    ReturnCode Seal(Nonce nonce, Span<const uint8_t> associatedData, Span<const uint8_t> plaintext,
        Span<uint8_t> ciphertext, Span<uint8_t> tag) const
    {
        auto rc = Check(plaintext, ciphertext, tag);
        CHECK_RETURN_CODE(rc);

        return Run(CRYPTO_CIPHER_OP_ENCRYPT, nonce, associatedData, plaintext, ciphertext.Take(plaintext.GetLength()),
            tag);
    }

    // InvalidData if the tag doesn't match, or IoError from a driver that doesn't tell it from a fault, as Mbed TLS's
    // from Zephyr 4.5. What was decrypted by then is unauthenticated, so `plaintext` is zeroed.
    ReturnCode Open(Nonce nonce, Span<const uint8_t> associatedData, Span<const uint8_t> ciphertext,
        Span<const uint8_t> tag, Span<uint8_t> plaintext) const
    {
        auto rc = Check(ciphertext, plaintext, tag);
        CHECK_RETURN_CODE(rc);

        return Run(CRYPTO_CIPHER_OP_DECRYPT, nonce, associatedData, ciphertext, plaintext.Take(ciphertext.GetLength()),
            tag);
    }

private:
    static constexpr uint32_t MaxKeyLength = 32;

    // The packet's lengths are ints.
    static constexpr uint32_t MaxLength = INT32_MAX;

    Array<uint8_t, MaxKeyLength> _key;
    uint32_t _keyLength = 0;

    ReturnCode Check(Span<const uint8_t> input, Span<const uint8_t> output, Span<const uint8_t> tag) const
    {
        if(_keyLength == 0)
        {
            return ReturnCode::InvalidState;
        }

        if(output.GetLength() < input.GetLength() || tag.GetLength() != TagLength || input.GetLength() > MaxLength)
        {
            return ReturnCode::InvalidLength;
        }

        // Bytes shifted from the input, rather than in place, would read back blocks already written.
        output = output.Take(input.GetLength());

        if(input.Overlaps(output) && !input.Take(1).Overlaps(output.Take(1)))
        {
            return ReturnCode::InvalidArgument;
        }

        // The tag would be written over ciphertext, or plaintext over the tag before it's compared.
        if(!output.IsEmpty() && tag.Overlaps(output))
        {
            return ReturnCode::InvalidArgument;
        }

        return ReturnCode::Success;
    }

    ReturnCode Run(cipher_op operation, Nonce nonce, Span<const uint8_t> associatedData, Span<const uint8_t> input,
        Span<uint8_t> output, Span<const uint8_t> tag) const
    {
        auto rc = FailIfNotReady();
        CHECK_RETURN_CODE(rc);

        bool inPlace = !input.IsEmpty() && input.Overlaps(output);
        auto capabilities = static_cast<uint32_t>(crypto_query_hwcaps(GetDevice()));

        if(inPlace && (capabilities & CAP_INPLACE_OPS) == 0)
        {
            return ReturnCode::NotSupported;
        }

        struct cipher_ctx context = {};
        context.key.bit_stream = _key.GetData();
        context.keylen = static_cast<uint16_t>(_keyLength);
        context.flags = CAP_RAW_KEY | CAP_SYNC_OPS | (inPlace ? CAP_INPLACE_OPS : CAP_SEPARATE_IO_BUFS);
        context.mode_params.gcm_info.nonce_len = NonceLength;
        context.mode_params.gcm_info.tag_len = TagLength;

        auto err = cipher_begin_session(GetDevice(), &context, CRYPTO_CIPHER_ALGO_AES, CRYPTO_CIPHER_MODE_GCM, operation);
        rc = err == -ENOSPC ? ReturnCode::Busy : ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        // Zephyr's packets aren't const-correct. The driver writes only the output, and the tag when sealing.
        struct cipher_pkt packet = {};
        packet.in_buf = const_cast<uint8_t*>(input.GetData());
        packet.in_len = static_cast<int>(input.GetLength());
        packet.out_buf = output.GetData();
        packet.out_buf_max = static_cast<int>(output.GetLength());

        struct cipher_aead_pkt aead = {};
        aead.pkt = &packet;
        aead.ad = const_cast<uint8_t*>(associatedData.GetData());
        aead.ad_len = associatedData.GetLength();
        aead.tag = const_cast<uint8_t*>(tag.GetData());

        err = cipher_gcm_op(&context, &aead, const_cast<uint8_t*>(nonce.GetData()));
        cipher_free_session(GetDevice(), &context);

        if(err < 0 && operation == CRYPTO_CIPHER_OP_DECRYPT)
        {
            // Not every driver clears what it decrypted before finding the tag wrong.
            output.Fill(0);
            return err == -EFAULT ? ReturnCode::InvalidData : ErrorConverter::Convert(err);
        }

        return ErrorConverter::Convert(err);
    }
};

}
