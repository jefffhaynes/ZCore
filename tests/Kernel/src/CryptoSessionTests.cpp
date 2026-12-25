#include <zephyr/device.h>
#include <zephyr/ztest.h>
#include "AesGcm.h"
#include "Hash.h"

namespace
{
    // A crypto device whose sessions all fail to begin.
    int beginResult;

    int QueryCapabilities(const struct device*)
    {
        return CAP_RAW_KEY | CAP_SYNC_OPS | CAP_SEPARATE_IO_BUFS | CAP_INPLACE_OPS;
    }

    int BeginCipher(const struct device*, struct cipher_ctx*, enum cipher_algo, enum cipher_mode, enum cipher_op)
    {
        return beginResult;
    }

    int FreeCipher(const struct device*, struct cipher_ctx*)
    {
        return 0;
    }

    int BeginHash(const struct device*, struct hash_ctx*, enum hash_algo)
    {
        return beginResult;
    }

    int FreeHash(const struct device*, struct hash_ctx*)
    {
        return 0;
    }

    DEVICE_API(crypto, api) = {
        .query_hw_caps = QueryCapabilities,
        .cipher_begin_session = BeginCipher,
        .cipher_free_session = FreeCipher,
        .hash_begin_session = BeginHash,
        .hash_free_session = FreeHash
    };

    DEVICE_DEFINE(fake_crypto, "fake_crypto", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, 0, &api);

    ReturnCode Seal()
    {
        AesGcm cipher(DEVICE_GET(fake_crypto));
        auto rc = cipher.SetKey(Array<uint8_t, 16>());
        CHECK_RETURN_CODE(rc);

        Array<uint8_t, AesGcm::NonceLength> nonce;
        Array<uint8_t, 4> data;
        Array<uint8_t, AesGcm::TagLength> tag;

        return cipher.Seal(nonce, Span<const uint8_t>(), data, data, tag);
    }
}

ZTEST_SUITE(crypto_session, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(crypto_session, test_no_session_free_is_busy)
{
    beginResult = -ENOSPC;
    Hash hash(DEVICE_GET(fake_crypto), Hash::Algorithm::Sha256);

    zassert_equal(hash.Begin(), ReturnCode::Busy);
    zassert_equal(Seal(), ReturnCode::Busy);
}

ZTEST(crypto_session, test_other_errors_are_the_drivers)
{
    beginResult = -EIO;
    Hash hash(DEVICE_GET(fake_crypto), Hash::Algorithm::Sha256);

    zassert_equal(hash.Begin(), ReturnCode::IoError);
    zassert_equal(Seal(), ReturnCode::IoError);
}
