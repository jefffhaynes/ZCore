#include <zephyr/ztest.h>
#include "Clock.h"
#include "Peer.h"
#include "Testing/WebSocketFrameTests.h"
#include "WebSocketClient.h"
#include "WebSocketPeer.h"

namespace
{
    constexpr uint16_t Port = 9002;
    constexpr IPEndPoint Server(IPAddress::Loopback(), Port);
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(2);

    // Over two segments.
    constexpr uint32_t LongLength = 4000;

    constexpr uint8_t Message[] = { 0x82, 0x03, 'a', 'b', 'c' };

    Array<uint8_t, LongLength> sent;
    Array<uint8_t, LongLength> received;

    void SetUp(void*)
    {
        uint32_t next = 0;

        for(auto& byte : sent)
        {
            byte = static_cast<uint8_t>(next++ * 7);
        }

        received.Fill(0);
    }

    // What the client makes of `frame`, which it expects to end the connection.
    ReturnCode ReceiveBadFrame(Span<const uint8_t> frame)
    {
        TcpListener listener(Port);
        auto rc = listener.Start();
        CHECK_RETURN_CODE(rc);

        Peer peer([&]
        {
            WebSocketPeer server;

            auto rc = server.Accept(listener);
            CHECK_RETURN_CODE(rc);

            rc = server.Send(frame);
            Clock::Sleep(TimeSpan::FromMilliseconds(100));

            return rc;
        });

        WebSocketClient client;
        rc = client.Connect(Server, "localhost", "/");
        CHECK_RETURN_CODE(rc);

        uint32_t length = 0;
        auto opcode = WebSocketOpcode::Continuation;
        rc = client.Receive(received, length, opcode, Patience);

        return client.IsOpen() || peer.Join() != ReturnCode::Success ? ReturnCode::InvalidState : rc;
    }
}

ZTEST_SUITE(web_socket_client, nullptr, nullptr, SetUp, nullptr, nullptr);

ZTEST(web_socket_client, test_messages_go_both_ways)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    WebSocketFrame::Header header;

    Peer peer([&]
    {
        WebSocketPeer server;

        auto rc = server.Accept(listener);
        CHECK_RETURN_CODE(rc);

        rc = server.Receive(header, received);
        CHECK_RETURN_CODE(rc);

        return server.Send(Message);
    });

    WebSocketClient client;
    zassert_equal(client.Connect(Server, "localhost", "/"), ReturnCode::Success);
    zassert_equal(client.GetStatus(), WebSocketClient::SwitchingProtocols);
    zassert_equal(client.Send(sent), ReturnCode::Success);

    Array<uint8_t, 8> buffer;
    uint32_t length = 0;
    auto opcode = WebSocketOpcode::Continuation;

    zassert_equal(client.Receive(buffer, length, opcode, Patience), ReturnCode::Success);
    zassert_equal(opcode, WebSocketOpcode::Binary);
    zassert_true(Span<const uint8_t>(Message).Skip(2).SequenceEquals(buffer.Take(length)), "received something else");

    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_equal(header.Length, LongLength);
    zassert_true(received.SequenceEquals(sent), "the server received something else");
}

ZTEST(web_socket_client, test_pings_dont_put_off_a_timeout)
{
    constexpr uint8_t Ping[] = { 0x89, 0x00 };
    constexpr uint32_t Pings = 10;
    constexpr TimeSpan Interval = TimeSpan::FromMilliseconds(100);
    constexpr TimeSpan Timeout = TimeSpan::FromMilliseconds(250);

    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    Peer peer([&]
    {
        WebSocketPeer server;

        auto rc = server.Accept(listener);
        CHECK_RETURN_CODE(rc);

        for(uint32_t i = 0; i < Pings; i++)
        {
            rc = server.Send(Ping);
            CHECK_RETURN_CODE(rc);

            Clock::Sleep(Interval);
        }

        rc = server.Send(Message);
        CHECK_RETURN_CODE(rc);

        for(uint32_t i = 0; i < Pings; i++)
        {
            WebSocketFrame::Header header;

            rc = server.Receive(header, received);
            CHECK_RETURN_CODE(rc);

            if(header.Opcode != WebSocketOpcode::Pong)
            {
                return ReturnCode::InvalidData;
            }
        }

        return ReturnCode::Success;
    });

    WebSocketClient client;
    zassert_equal(client.Connect(Server, "localhost", "/"), ReturnCode::Success);

    Array<uint8_t, 8> buffer;
    uint32_t length = 0;
    auto opcode = WebSocketOpcode::Continuation;

    auto start = Clock::GetUptime();
    zassert_equal(client.Receive(buffer, length, opcode, Timeout), ReturnCode::Timeout);

    auto waited = Clock::GetUptime() - start;
    zassert_true(waited >= Timeout && waited < Timeout + Interval, "waited %d ms",
        static_cast<int>(waited.ToMilliseconds()));

    // The connection is as good as it was.
    zassert_equal(client.Receive(buffer, length, opcode, Patience), ReturnCode::Success);
    zassert_equal(opcode, WebSocketOpcode::Binary);
    zassert_equal(peer.Join(), ReturnCode::Success);
}

ZTEST(web_socket_client, test_a_reserved_opcode_ends_the_connection)
{
    constexpr uint8_t Data[] = { 0x83, 0x02, 'h', 'i' };
    constexpr uint8_t Control[] = { 0x8B, 0x02, 'h', 'i' };

    zassert_equal(ReceiveBadFrame(Data), ReturnCode::InvalidData);
    zassert_equal(ReceiveBadFrame(Control), ReturnCode::InvalidData);
}

ZTEST(web_socket_client, test_a_request_too_long_is_refused)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    Array<char, WebSocketClient::MaxRequestLength> path;
    path.Fill('/');

    WebSocketClient client;
    zassert_equal(client.Connect(Server, "localhost", path.AsSpan()), ReturnCode::InvalidLength);
    zassert_false(client.IsOpen());
}

ZTEST(web_socket_client, test_a_dropped_connection_isnt_a_message_too_long)
{
    constexpr uint8_t Cut[] = { 0x82, 0x03, 'a' };

    // The server closes the connection with the message only started.
    zassert_equal(ReceiveBadFrame(Cut), ReturnCode::Disconnected);

    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    Peer peer([&]
    {
        WebSocketPeer server;

        auto rc = server.Accept(listener);
        CHECK_RETURN_CODE(rc);

        rc = server.Send(Message);
        CHECK_RETURN_CODE(rc);

        return server.Send(Message);
    });

    WebSocketClient client;
    zassert_equal(client.Connect(Server, "localhost", "/"), ReturnCode::Success);

    uint32_t length = 0;
    auto opcode = WebSocketOpcode::Continuation;

    // One byte short, so the message is skipped, and the connection goes on.
    zassert_equal(client.Receive(received.Take(2), length, opcode, Patience), ReturnCode::InvalidLength);
    zassert_true(client.IsOpen());
    zassert_equal(client.Receive(received, length, opcode, Patience), ReturnCode::Success);
    zassert_equal(length, 3);
    zassert_equal(peer.Join(), ReturnCode::Success);
}
