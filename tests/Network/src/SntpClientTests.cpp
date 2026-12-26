#include <zephyr/ztest.h>
#include "BufferShortage.h"
#include "Peer.h"
#include "SntpClient.h"
#include "SpanWriter.h"
#include "Testing/SntpPacketTests.h"
#include "UdpClient.h"

using namespace ZCore;

namespace
{
    constexpr IPEndPoint Server(IPAddress::Loopback(), SntpClient::Port);
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(1);

    // 2026-10-10 00:00:00 UTC in seconds since 1900, in the top half of a timestamp.
    constexpr uint64_t Midnight = 0xEE73FE8000000000;
    constexpr int64_t MidnightSeconds = 1791590400;

    using Datagram = Array<uint8_t, 200>;

    ReturnCode WriteAnswer(Span<const uint8_t> question, uint64_t received, uint64_t sent, Span<uint8_t> answer)
    {
        constexpr uint32_t StampOffset = 40;
        constexpr uint8_t Start[] = {
            0x24, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            'G', 'P', 'S', 0, 0, 0, 0, 0, 0, 0, 0, 0
        };

        SpanWriter<uint8_t> writer(answer, Endianness::BigEndian);

        for(auto part : { Span<const uint8_t>(Start), question.Skip(StampOffset) })
        {
            auto rc = writer.Write(part);
            CHECK_RETURN_CODE(rc);
        }

        auto rc = writer.Write(received);
        CHECK_RETURN_CODE(rc);

        return writer.Write(sent);
    }

    // Whether the server answers some other question.
    enum class Other
    {
        Never,
        First,
        Only
    };

    // `stray` first sends the client something, if there is one.
    ReturnCode Query(SntpTime& time, uint64_t received, uint32_t length, UdpClient* stray = nullptr, Other other = Other::Never)
    {
        UdpClient server(SntpClient::Port);
        auto rc = server.Open();
        CHECK_RETURN_CODE(rc);

        Peer peer([&]
        {
            Array<uint8_t, SntpPacket::Length> question;
            uint32_t questionLength = 0;
            IPEndPoint client;

            auto rc = server.Receive(question, questionLength, client, Patience);
            CHECK_RETURN_CODE(rc);

            Datagram datagram;

            if(stray != nullptr)
            {
                rc = stray->Send(datagram, client);
                CHECK_RETURN_CODE(rc);
            }

            if(other != Other::Never)
            {
                Array<uint8_t, SntpPacket::Length> otherQuestion;

                rc = WriteAnswer(otherQuestion, received, Midnight, datagram);
                CHECK_RETURN_CODE(rc);

                rc = server.Send(datagram.Take(length), client);

                if(rc != ReturnCode::Success || other == Other::Only)
                {
                    return rc;
                }
            }

            rc = WriteAnswer(question, received, Midnight, datagram);
            CHECK_RETURN_CODE(rc);

            return server.Send(datagram.Take(length), client);
        });

        rc = SntpClient(Server).Query(time, Patience);

        return peer.Join() == ReturnCode::Success ? rc : ReturnCode::InvalidState;
    }
}

ZTEST_SUITE(sntp_client, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(sntp_client, test_an_answer_gives_the_time)
{
    SntpTime time;

    zassert_equal(Query(time, Midnight, SntpPacket::Length), ReturnCode::Success);
    zassert_equal(time.Time.ToUnixTimeSeconds(), MidnightSeconds);
}

ZTEST(sntp_client, test_an_answer_may_carry_more)
{
    SntpTime time;

    zassert_equal(Query(time, Midnight, Datagram().GetLength()), ReturnCode::Success);
    zassert_equal(time.Time.ToUnixTimeSeconds(), MidnightSeconds);
}

ZTEST(sntp_client, test_a_long_datagram_from_elsewhere_is_passed_over)
{
    SntpTime time;
    UdpClient stray;

    zassert_equal(stray.Open(), ReturnCode::Success);
    zassert_equal(Query(time, Midnight, SntpPacket::Length, &stray), ReturnCode::Success);
    zassert_equal(time.Time.ToUnixTimeSeconds(), MidnightSeconds);
}

ZTEST(sntp_client, test_an_answer_without_a_receive_time_is_refused)
{
    SntpTime time;

    zassert_equal(Query(time, 0, SntpPacket::Length), ReturnCode::InvalidData);
}

ZTEST(sntp_client, test_no_answer_times_out)
{
    SntpTime time;

    zassert_equal(SntpClient(Server).Query(time, Patience), ReturnCode::Timeout);
}

ZTEST(sntp_client, test_an_answer_to_another_question_is_passed_over)
{
    SntpTime time;

    zassert_equal(Query(time, Midnight, SntpPacket::Length, nullptr, Other::First), ReturnCode::Success);
    zassert_equal(time.Time.ToUnixTimeSeconds(), MidnightSeconds);
}

ZTEST(sntp_client, test_only_an_answer_to_another_question)
{
    SntpTime time;

    zassert_equal(Query(time, Midnight, SntpPacket::Length, nullptr, Other::Only), ReturnCode::InvalidData);
}

ZTEST(sntp_client, test_a_query_doesnt_wait_long_for_buffers)
{
    // The stack's own wait for one at each try.
    constexpr TimeSpan Try = TimeSpan::FromSeconds(1);

    SntpTime time;
    BufferShortage shortage;

    auto start = Clock::GetUptime();
    zassert_equal(SntpClient(Server).Query(time, Patience), ReturnCode::Timeout);

    auto waited = Clock::GetUptime() - start;
    zassert_true(waited <= Patience + Try, "waited %d ms", static_cast<int>(waited.ToMilliseconds()));
}
