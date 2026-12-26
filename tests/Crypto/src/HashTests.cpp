#include <zephyr/device.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "CryptographicOperations.h"
#include "Hash.h"
#include "Hkdf.h"
#include "Hmac.h"

using namespace ZCore;

namespace
{
    constexpr uint8_t Abc[] = { 'a', 'b', 'c' };

    constexpr uint8_t AbcDigest[] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad };

    // RFC 4231, case 2.
    constexpr uint8_t Key[] = { 'J', 'e', 'f', 'e' };
    constexpr char Message[] = "what do ya want for nothing?";

    constexpr uint8_t MessageMac[] = {
        0x5b, 0xdc, 0xc1, 0x46, 0xbf, 0x60, 0x75, 0x4e, 0x6a, 0x04, 0x24, 0x26, 0x08, 0x95, 0x75, 0xc7,
        0x5a, 0x00, 0x3f, 0x08, 0x9d, 0x27, 0x39, 0x83, 0x9d, 0xec, 0x58, 0xb9, 0x64, 0xec, 0x38, 0x43 };

    using Digest = Array<uint8_t, 32>;

    const struct device* MbedTls()
    {
        return device_get_binding(CONFIG_CRYPTO_MBEDTLS_SHIM_DRV_NAME);
    }

    Span<const uint8_t> GetMessage()
    {
        return Span<const char>(Message).Take(sizeof(Message) - 1).AsConstBytes();
    }

    // Checks that `hash` still works, by a MAC whose value is known.
    void CheckMac(IHash& hash)
    {
        Hmac hmac(hash);
        Digest mac;

        zassert_equal(hmac.Compute(Key, GetMessage(), mac), ReturnCode::Success);
        zassert_true(mac.SequenceEquals(MessageMac));
    }

    // Takes only what Zephyr's STM32 HASH driver does: both buffers, and the whole of the data at once.
    struct WholeDriver
    {
        uint32_t Sessions;
        size_t Length;
    };

    WholeDriver wholeDriver;

    int HashWhole(struct hash_ctx*, struct hash_pkt* packet, bool finish)
    {
        if(packet->in_buf == nullptr || packet->out_buf == nullptr)
        {
            return -EINVAL;
        }

        if(!finish)
        {
            return -ENOTSUP;
        }

        wholeDriver.Length = packet->in_len;
        *packet->out_buf = 0x5a;
        return 0;
    }

    int BeginWhole(const struct device*, struct hash_ctx* context, enum hash_algo)
    {
        wholeDriver.Sessions++;
        context->hash_hndlr = HashWhole;
        return 0;
    }

    int FreeWhole(const struct device*, struct hash_ctx*)
    {
        wholeDriver.Sessions--;
        return 0;
    }

    int QueryCapabilities(const struct device*)
    {
        return CAP_SYNC_OPS | CAP_SEPARATE_IO_BUFS;
    }

    DEVICE_API(crypto, api) = {
        .query_hw_caps = QueryCapabilities,
        .hash_begin_session = BeginWhole,
        .hash_free_session = FreeWhole
    };

    DEVICE_DEFINE(whole_hash, "whole_hash", nullptr, nullptr, nullptr, nullptr, POST_KERNEL, 0, &api);

    void Reset(void*)
    {
        wholeDriver = {};
    }
}

ZTEST_SUITE(hash, nullptr, nullptr, Reset, nullptr, nullptr);

ZTEST(hash, test_whole_and_in_parts)
{
    Hash hash(MbedTls(), Hash::Algorithm::Sha256);
    Span<const uint8_t> data(Abc);
    Digest digest;

    zassert_equal(hash.Compute(data, digest), ReturnCode::Success);
    zassert_true(digest.SequenceEquals(AbcDigest));

    digest.Fill(0);
    zassert_equal(hash.Begin(), ReturnCode::Success);
    zassert_equal(hash.Update(data.Take(1)), ReturnCode::Success);
    zassert_equal(hash.Update(data.Skip(1)), ReturnCode::Success);
    zassert_equal(hash.Finish(digest), ReturnCode::Success);
    zassert_true(digest.SequenceEquals(AbcDigest));
}

ZTEST(hash, test_begin_drops_a_computation_left_open)
{
    Hash hash(MbedTls(), Hash::Algorithm::Sha256);
    Span<const uint8_t> data(Abc);
    Digest digest;

    // More times than the driver has sessions.
    for(int i = 0; i < 5; i++)
    {
        zassert_equal(hash.Begin(), ReturnCode::Success);
        zassert_equal(hash.Update(data), ReturnCode::Success);
    }

    zassert_equal(hash.Compute(data, digest), ReturnCode::Success);
    zassert_true(digest.SequenceEquals(AbcDigest));
}

ZTEST(hash, test_a_mac_of_the_wrong_length_leaves_the_hash_usable)
{
    Hash hash(MbedTls(), Hash::Algorithm::Sha256);
    Array<uint8_t, 16> truncated;

    zassert_equal(Hmac(hash).Compute(Key, GetMessage(), truncated), ReturnCode::InvalidLength);
    CheckMac(hash);

    zassert_equal(Hkdf(hash).Extract(Key, GetMessage(), truncated), ReturnCode::InvalidLength);
    CheckMac(hash);
}

ZTEST(hash, test_an_abandoned_hmac_leaves_the_hash_usable)
{
    Hash hash(MbedTls(), Hash::Algorithm::Sha256);

    {
        Hmac abandoned(hash);
        zassert_equal(abandoned.Begin(Key), ReturnCode::Success);
    }

    CheckMac(hash);
}

ZTEST(hash, test_an_abandoned_hmac_leaves_the_driver_to_others)
{
    Array<uint8_t, 16> truncated;

    // More than the driver has sessions.
    Hash first(MbedTls(), Hash::Algorithm::Sha256);
    Hash second(MbedTls(), Hash::Algorithm::Sha256);
    Hash third(MbedTls(), Hash::Algorithm::Sha256);
    const Array<IHash*, 3> hashes = { &first, &second, &third };

    for(auto* hash : hashes)
    {
        Hmac abandoned(*hash);
        zassert_equal(abandoned.Begin(Key), ReturnCode::Success);
        zassert_equal(abandoned.Finish(truncated), ReturnCode::InvalidLength);
    }

    Hash other(MbedTls(), Hash::Algorithm::Sha256);
    CheckMac(other);
}

ZTEST(hash, test_a_mac_is_verified)
{
    Hash hash(MbedTls(), Hash::Algorithm::Sha256);
    Hmac hmac(hash);
    Digest mac;
    zassert_equal(hmac.Compute(Key, GetMessage(), mac), ReturnCode::Success);

    auto verify = [&](Span<const uint8_t> expected)
    {
        zassert_equal(hmac.Begin(Key), ReturnCode::Success);
        zassert_equal(hmac.Update(GetMessage()), ReturnCode::Success);
        return hmac.Verify(expected);
    };

    zassert_equal(verify(MessageMac), ReturnCode::Success);
    zassert_equal(verify(mac.Take(31)), ReturnCode::InvalidLength);

    for(uint32_t i : { 0, 31 })
    {
        auto wrong = mac;
        uint8_t byte = 0;
        zassert_true(wrong.TryGet(i, byte));
        zassert_true(wrong.TrySet(i, byte ^ 0x80));
        zassert_equal(verify(wrong), ReturnCode::InvalidData);
    }
}

ZTEST(hash, test_fixed_time_equals)
{
    const Array<uint8_t, 3> data = { 1, 2, 3 };
    const Array<uint8_t, 3> same = { 1, 2, 3 };
    const Array<uint8_t, 3> firstDiffers = { 0, 2, 3 };
    const Array<uint8_t, 3> lastDiffers = { 1, 2, 4 };

    zassert_true(CryptographicOperations::FixedTimeEquals(data, same));
    zassert_false(CryptographicOperations::FixedTimeEquals(data, firstDiffers));
    zassert_false(CryptographicOperations::FixedTimeEquals(data, lastDiffers));
    zassert_false(CryptographicOperations::FixedTimeEquals(data, same.Take(2)));
    zassert_true(CryptographicOperations::FixedTimeEquals(data.Take(0), same.Take(0)));
}

ZTEST(hash, test_hkdf_refuses_to_write_over_what_its_still_reading)
{
    Hash hash(MbedTls(), Hash::Algorithm::Sha256);
    Hkdf hkdf(hash);
    Array<uint8_t, 80> memory;
    auto first = memory.Take(32);
    auto last = memory.Skip(48);

    zassert_equal(hkdf.Expand(first, last, memory.Skip(16)), ReturnCode::InvalidArgument);
    zassert_equal(hkdf.Expand(last, first, memory.Take(33)), ReturnCode::InvalidArgument);
    zassert_equal(hkdf.DeriveKey(Key, Key, first, memory.Take(33)), ReturnCode::InvalidArgument);

    // One digest is written only once everything has been read.
    Digest expected;
    zassert_equal(hkdf.Expand(first, last, expected), ReturnCode::Success);
    zassert_equal(hkdf.Expand(first, last, first), ReturnCode::Success);
    zassert_true(first.SequenceEquals(expected.AsSpan()));
}

ZTEST(hash, test_hkdf)
{
    // RFC 5869, case 3.
    constexpr uint8_t expected[] = {
        0x8d, 0xa4, 0xe7, 0x75, 0xa5, 0x63, 0xc1, 0x8f, 0x71, 0x5f, 0x80, 0x2a, 0x06, 0x3c, 0x5a, 0x31,
        0xb8, 0xa1, 0x1f, 0x5c, 0x5e, 0xe1, 0x87, 0x9e, 0xc3, 0x45, 0x4e, 0x5f, 0x3c, 0x73, 0x8d, 0x2d,
        0x9d, 0x20, 0x13, 0x95, 0xfa, 0xa4, 0xb6, 0x1a, 0x96, 0xc8 };

    Hash hash(MbedTls(), Hash::Algorithm::Sha256);
    Array<uint8_t, 22> secret;
    secret.Fill(0x0b);
    Array<uint8_t, 42> key;

    zassert_equal(Hkdf(hash).DeriveKey(secret, Span<const uint8_t>(), Span<const uint8_t>(), key), ReturnCode::Success);
    zassert_true(key.SequenceEquals(expected));
}

ZTEST(hash, test_compute_works_where_the_driver_wont_hash_in_parts)
{
    Hash hash(DEVICE_GET(whole_hash), Hash::Algorithm::Sha256);
    Digest digest;

    zassert_equal(hash.Compute(Abc, digest), ReturnCode::Success);
    zassert_equal(wholeDriver.Length, sizeof(Abc));
    zassert_equal(digest.Get<0>(), 0x5a);
    zassert_equal(wholeDriver.Sessions, 0);
}

ZTEST(hash, test_nothing_can_be_hashed)
{
    Hash hash(DEVICE_GET(whole_hash), Hash::Algorithm::Sha256);
    Digest digest;

    zassert_equal(hash.Compute(Span<const uint8_t>(), digest), ReturnCode::Success);
    zassert_equal(digest.Get<0>(), 0x5a);
}

ZTEST(hash, test_a_part_the_driver_refuses_closes_the_session)
{
    Hash hash(DEVICE_GET(whole_hash), Hash::Algorithm::Sha256);
    Digest mac;

    zassert_not_equal(Hmac(hash).Compute(Key, GetMessage(), mac), ReturnCode::Success);
    zassert_equal(wholeDriver.Sessions, 0);
}

ZTEST(hash, test_zero_memory)
{
    Array<uint8_t, 5> data;
    data.Fill(0xff);
    CryptographicOperations::ZeroMemory(data.Take(4));

    zassert_true(data.SequenceEquals(Array<uint8_t, 5>{ 0, 0, 0, 0, 0xff }));
}
