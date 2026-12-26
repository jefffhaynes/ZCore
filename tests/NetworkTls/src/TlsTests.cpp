#include <algorithm>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_stats.h>
#include <zephyr/ztest.h>
#include "Cable.h"
#include "Clock.h"
#include "Peer.h"
#include "TcpListener.h"
#include "Tls.h"
#include "WebSocketClient.h"
#include "WebSocketPeer.h"

using namespace ZCore;

namespace
{
    constexpr uint8_t Authority[] = {
#include "ca_cert.inc"
    };

    constexpr uint8_t Certificate[] = {
#include "server_cert.inc"
    };

    constexpr uint8_t PrivateKey[] = {
#include "server_privkey.inc"
    };

    constexpr int TrustedTag = 1;
    constexpr int OtherTag = 2;
    constexpr int ServerTag = 3;

    // One the server's certificate is for.
    constexpr String Name("zephyr.local");

    constexpr uint16_t Port = 9443;
    constexpr IPEndPoint Server(IPAddress::Loopback(), Port);
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(2);

    void* AddCredentials()
    {
        zassert_equal(TlsCredentials::AddAuthority(TrustedTag, Authority), ReturnCode::Success);
        zassert_equal(TlsCredentials::AddCertificate(ServerTag, Certificate), ReturnCode::Success);
        zassert_equal(TlsCredentials::AddPrivateKey(ServerTag, PrivateKey), ReturnCode::Success);

        // Not one that signed the server's certificate, though it is that certificate.
        zassert_equal(TlsCredentials::AddAuthority(OtherTag, Certificate), ReturnCode::Success);

        return nullptr;
    }

    ReturnCode Connect(TcpListener& listener, TlsOptions options)
    {
        constexpr uint8_t Greeting[] = { 1, 2, 3 };

        Peer peer([&]
        {
            TcpClient connection;

            auto rc = listener.Accept(connection, Patience);
            CHECK_RETURN_CODE(rc);

            return connection.Write(Greeting);
        });

        TcpClient client(options);
        auto rc = client.Connect(Server);
        CHECK_RETURN_CODE(rc);

        Array<uint8_t, sizeof(Greeting)> received;
        rc = client.Read(received, Patience);
        CHECK_RETURN_CODE(rc);

        return received.AsFixedSpan().SequenceEquals(Greeting) ? peer.Join() : ReturnCode::InvalidData;
    }

    ReturnCode Connect(TlsOptions options)
    {
        TcpListener listener(Port, TlsOptions(ServerTag, String()));
        auto rc = listener.Start();
        CHECK_RETURN_CODE(rc);

        return Connect(listener, options);
    }

    // After a write that takes nothing, the next one is for more, as when an app adds to what it has to send. All of them
    // are for less than a record, or TLS would cut them to the same length.
    ReturnCode WriteAsRoomAppears(TcpClient& client, Span<const uint8_t> data, uint32_t& waits)
    {
        constexpr uint32_t Step = 100;

        uint32_t offered = Step;
        auto start = Clock::GetUptime();

        while(!data.IsEmpty())
        {
            uint32_t written = 0;
            auto rc = client.Write(data.Take(offered), written);
            CHECK_RETURN_CODE(rc);

            if(written > 0)
            {
                data = data.Skip(written);
                offered = Step;
                continue;
            }

            if(Clock::GetUptime() - start > Patience * 2)
            {
                return ReturnCode::Timeout;
            }

            waits++;
            offered = std::min(offered + Step, 10 * Step);
            Clock::Sleep(TimeSpan::FromMilliseconds(10));
        }

        return ReturnCode::Success;
    }

    uint32_t GetSegmentsSent()
    {
        struct net_stats_tcp statistics = {};
        zassert_equal(net_mgmt(NET_REQUEST_STATS_GET_TCP, nullptr, &statistics, sizeof(statistics)), 0);

        return statistics.sent;
    }
}

ZTEST_SUITE(tls, nullptr, AddCredentials, nullptr, nullptr, nullptr);

ZTEST(tls, test_a_server_proves_its_name)
{
    zassert_equal(Connect(TlsOptions(TrustedTag, Name)), ReturnCode::Success);
    zassert_not_equal(Connect(TlsOptions(TrustedTag, "elsewhere.local")), ReturnCode::Success, "it's for another name");
    zassert_not_equal(Connect(TlsOptions(OtherTag, Name)), ReturnCode::Success, "its authority isn't trusted");
}

ZTEST(tls, test_an_empty_name_is_left_unchecked)
{
    zassert_equal(Connect(TlsOptions(TrustedTag, String())), ReturnCode::Success);
    zassert_not_equal(Connect(TlsOptions(OtherTag, String())), ReturnCode::Success, "its authority isn't trusted");
}

ZTEST(tls, test_a_listener_outlasts_pulled_cables)
{
    TcpListener listener(Port, TlsOptions(ServerTag, String()));
    zassert_equal(listener.Start(), ReturnCode::Success);

    for(uint32_t pull = 0; pull < 2; pull++)
    {
        Cable::PullOut();
        Cable::PutIn();

        TcpClient nobody;
        zassert_equal(listener.Accept(nobody, TimeSpan::Zero()), ReturnCode::Timeout);
    }

    zassert_equal(Connect(listener, TlsOptions(TrustedTag, Name)), ReturnCode::Success);
}

ZTEST(tls, test_a_client_that_fails_the_handshake_isnt_the_last)
{
    TcpListener listener(Port, TlsOptions(ServerTag, String()));
    zassert_equal(listener.Start(), ReturnCode::Success);

    zassert_not_equal(Connect(listener, TlsOptions(OtherTag, Name)), ReturnCode::Success, "its authority isn't trusted");
    zassert_equal(Connect(listener, TlsOptions(TrustedTag, Name)), ReturnCode::Success);
}

#if defined(ZSOCK_TLS_HANDSHAKE_ON_ACCEPT)

ZTEST(tls, test_a_silent_client_holds_up_nobody)
{
    TcpListener listener(Port, TlsOptions(ServerTag, String()));
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient silent;
    TcpClient connection;
    zassert_equal(silent.Connect(Server), ReturnCode::Success);

    auto start = Clock::GetUptime();
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);
    zassert_equal(Connect(listener, TlsOptions(TrustedTag, Name)), ReturnCode::Success);
    zassert_true(Clock::GetUptime() - start < Patience, "the next client had to wait");

    // Its own connection is only quiet, until the stack gives up on the handshake.
    Array<uint8_t, 1> received;
    zassert_equal(connection.Read(received, Patience), ReturnCode::Timeout);

    Clock::Sleep(TimeSpan::FromMilliseconds(CONFIG_NET_SOCKETS_TLS_CONNECT_TIMEOUT));
    zassert_equal(connection.Read(received, Patience), ReturnCode::Disconnected);
    zassert_equal(connection.Write(received), ReturnCode::Disconnected);
}

#else

ZTEST(tls, test_a_silent_client_is_a_timeout)
{
    TcpListener listener(Port, TlsOptions(ServerTag, String()));
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient silent;
    TcpClient connection;
    zassert_equal(silent.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Timeout);
    zassert_false(connection.IsOpen());

    zassert_equal(Connect(listener, TlsOptions(TrustedTag, Name)), ReturnCode::Success, "it's still good for the next");
}

#endif

ZTEST(tls, test_a_write_of_what_there_is_room_for_loses_nothing)
{
    // More than the stack's windows hold, so that the peer's pause stops a write in the middle of a record.
    static Array<uint8_t, 60000> sent;
    static Array<uint8_t, sent.GetLength()> received;
    uint32_t next = 0;

    for(auto& byte : sent)
    {
        byte = static_cast<uint8_t>(next++ * 7 / 5);
    }

    for(bool isFromServer : { false, true })
    {
        received.Fill(0);

        TcpListener listener(Port, TlsOptions(ServerTag, String()));
        zassert_equal(listener.Start(), ReturnCode::Success);

        uint32_t waits = 0;

        auto pass = [&](TcpClient& client, bool isWriting)
        {
            if(isWriting)
            {
                return WriteAsRoomAppears(client, sent, waits);
            }

            Clock::Sleep(Patience / 4);
            return client.Read(received, Patience);
        };

        Peer peer([&]
        {
            TcpClient connection;

            auto rc = listener.Accept(connection, Patience);
            CHECK_RETURN_CODE(rc);

            rc = pass(connection, isFromServer);
            CHECK_RETURN_CODE(rc);

            // Or what it has just written could be lost.
            Clock::Sleep(Patience / 4);
            return ReturnCode::Success;
        });

        TcpClient client(TlsOptions(TrustedTag, Name));
        zassert_equal(client.Connect(Server), ReturnCode::Success);
        zassert_equal(pass(client, !isFromServer), ReturnCode::Success);
        zassert_equal(peer.Join(), ReturnCode::Success);
        zassert_true(received.SequenceEquals(sent), "something else arrived");
        zassert_true(waits > 0, "there was always room");
    }
}

ZTEST(tls, test_a_web_socket_fills_its_segments)
{
    // How many the message takes. If the others spilled into a second there would be about twice as many. The stack
    // counts a few acknowledgments with them.
    constexpr uint32_t Segments = 16;
    constexpr uint32_t Acknowledgments = Segments / 2;

    static Array<uint8_t, 1400 * Segments> sent;
    static Array<uint8_t, sent.GetLength()> received;
    sent.Fill(0x5A);

    TcpListener listener(Port, TlsOptions(ServerTag, String()));
    zassert_equal(listener.Start(), ReturnCode::Success);

    Peer peer([&]
    {
        WebSocketPeer server;
        WebSocketFrame::Header header;

        auto rc = server.Accept(listener);
        CHECK_RETURN_CODE(rc);

        return server.Receive(header, received);
    });

    WebSocketClient client(TlsOptions(TrustedTag, Name));
    zassert_equal(client.Connect(Server, Name, "/"), ReturnCode::Success);

    auto before = GetSegmentsSent();
    zassert_equal(client.Send(sent), ReturnCode::Success);
    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "the server received something else");

    auto count = GetSegmentsSent() - before;
    zassert_true(count >= Segments && count <= Segments + Acknowledgments, "%u segments", count);
}
