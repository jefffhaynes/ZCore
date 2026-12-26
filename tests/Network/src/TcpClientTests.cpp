#include <zephyr/net/loopback.h>
#include <zephyr/net/net_pkt.h>
#include <zephyr/version.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "Crc.h"
#include "NetworkInterface.h"
#include "Peer.h"
#include "Streams/BoundedInputStream.h"
#include "Streams/CrcInputStream.h"
#include "Streams/StreamReader.h"
#include "TcpListener.h"

namespace
{
    constexpr uint16_t Port = 9001;
    constexpr IPEndPoint Server(IPAddress::Loopback(), Port);
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(2);
    constexpr TimeSpan Delay = TimeSpan::FromMilliseconds(500);

    // More than the stack's windows hold.
    constexpr uint32_t LongLength = 8000;

    Array<uint8_t, LongLength> sent;
    Array<uint8_t, LongLength> received;

    class BufferShortage
    {
    public:
        BufferShortage() : _packet(net_pkt_alloc_on_iface(NetworkInterface::GetDefault().GetInterface(), K_NO_WAIT))
        {
            while(_packet != nullptr && net_pkt_alloc_buffer_raw(_packet, 1, K_NO_WAIT) == 0)
            {
            }
        }

        ~BufferShortage()
        {
            End();
        }

        void End()
        {
            if(_packet != nullptr)
            {
                net_pkt_unref(_packet);
                _packet = nullptr;
            }
        }

    private:
        struct net_pkt* _packet;
    };

    void SetUp(void*)
    {
        uint32_t next = 0;

        for(auto& byte : sent)
        {
            byte = static_cast<uint8_t>(next++ * 7);
        }

        received.Fill(0);
    }

    void RestoreLink(void*)
    {
        loopback_set_packet_drop_ratio(0);
    }
}

ZTEST_SUITE(tcp_client, nullptr, nullptr, SetUp, RestoreLink, nullptr);

ZTEST(tcp_client, test_data_arrives_until_the_peer_closes)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    Peer peer([&]
    {
        TcpClient connection;

        auto rc = listener.Accept(connection, Patience);
        CHECK_RETURN_CODE(rc);

        return connection.Write(sent);
    });

    TcpClient client;
    zassert_equal(client.Connect(Server), ReturnCode::Success);

    zassert_equal(client.Read(received, Patience), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "read something else");

    zassert_equal(client.Read(received.Take(1), Patience), ReturnCode::Disconnected);
    zassert_true(client.IsEndOfStream());
    zassert_equal(peer.Join(), ReturnCode::Success);
}

ZTEST(tcp_client, test_the_peer_closing_is_the_same_error_through_a_stream)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient client;
    TcpClient connection;
    zassert_equal(client.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);

    zassert_equal(connection.Write(sent.Take(3)), ReturnCode::Success);
    zassert_equal(connection.Close(), ReturnCode::Success);

    InputStream& stream = client;
    zassert_equal(stream.Read(received.Take(4), Patience), ReturnCode::Disconnected);

    StreamReader reader(stream);
    uint32_t value = 0;
    zassert_equal(reader.Read(value, Patience), ReturnCode::Disconnected);
    zassert_equal(reader.Advance(1, Patience), ReturnCode::Disconnected);

    Crc8<> crc;
    CrcInputStream checked(stream, crc);
    zassert_equal(checked.Read(received.Take(1), Patience), ReturnCode::Disconnected);

    BoundedInputStream bounded(stream, 1);
    zassert_equal(bounded.Read(received.Take(1), Patience), ReturnCode::Disconnected);

    BoundedInputStream finished(stream, 0);
    zassert_equal(finished.Read(received.Take(1), Patience), ReturnCode::InvalidLength, "its own end, not the peer's");
}

ZTEST(tcp_client, test_a_quiet_peer_times_out)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient client;
    TcpClient connection;
    zassert_equal(listener.Accept(connection, Delay), ReturnCode::Timeout, "nobody has connected");
    zassert_equal(client.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Delay), ReturnCode::Success);

    zassert_equal(client.WaitForData(Delay), ReturnCode::Timeout);
    zassert_equal(client.Read(received.Take(1), Delay), ReturnCode::Timeout);
    zassert_false(client.IsEndOfStream());
}

ZTEST(tcp_client, test_a_closed_client_says_so)
{
    TcpClient client;
    IPEndPoint endPoint;

    zassert_equal(client.GetLocalEndPoint(endPoint), ReturnCode::InvalidState);
    zassert_equal(client.GetRemoteEndPoint(endPoint), ReturnCode::InvalidState);
    zassert_equal(client.SetNoDelay(true), ReturnCode::InvalidState);
}

ZTEST(tcp_client, test_a_refused_connection_is_disconnected)
{
    TcpClient client;

    zassert_equal(client.Connect(Server), ReturnCode::Disconnected);
    zassert_false(client.IsOpen());
}

ZTEST(tcp_client, test_a_port_in_use_is_busy)
{
    TcpListener first(Port);
    TcpListener second(Port);

    zassert_equal(first.Start(), ReturnCode::Success);
    zassert_equal(second.Start(), ReturnCode::Busy);
}

ZTEST(tcp_client, test_a_lost_interface_ends_the_connection)
{
    // Before Zephyr 4.3, a connection outlasts its interface.
    if(ZEPHYR_VERSION_CODE < ZEPHYR_VERSION(4, 3, 0))
    {
        ztest_test_skip();
    }

    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient client;
    TcpClient connection;
    zassert_equal(client.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);

    // Zephyr 4.3 crashes the second time an interface goes while the same listener is open.
    zassert_equal(listener.Close(), ReturnCode::Success);

    auto interface = NetworkInterface::GetDefault().GetInterface();
    zassert_ok(net_if_down(interface));

    auto rc = client.Read(received.Take(1), Patience);
    zassert_ok(net_if_up(interface));

    zassert_equal(rc, ReturnCode::Disconnected);
}

ZTEST(tcp_client, test_a_write_waits_for_buffers)
{
    // Less than the stack's windows hold, so the first half is written without the peer reading.
    constexpr uint32_t Half = LongLength / 2;

    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient client(Patience);
    TcpClient connection;
    zassert_equal(client.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);

    // The pause lets the stack free the buffers the first half was sent from, so that the shortage takes those too.
    zassert_equal(client.Write(sent.Take(Half)), ReturnCode::Success);
    Clock::Sleep(Delay);

    BufferShortage shortage;

    Peer peer([&]
    {
        Clock::Sleep(Delay);
        shortage.End();

        return connection.Read(received, Patience);
    });

    auto start = Clock::GetUptime();
    zassert_equal(client.Write(sent.Skip(Half)), ReturnCode::Success);
    zassert_true(Clock::GetUptime() - start >= Delay, "there was no shortage");

    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "something else arrived, or in another order");
}

ZTEST(tcp_client, test_a_write_gives_up_on_buffers_after_its_timeout)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient client(Delay);
    TcpClient connection;
    zassert_equal(client.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);

    BufferShortage shortage;

    auto start = Clock::GetUptime();
    zassert_equal(client.Write(sent.Take(3)), ReturnCode::Timeout);

    auto waited = Clock::GetUptime() - start;
    zassert_true(waited >= Delay && waited < Delay * 2, "waited %d ms", static_cast<int>(waited.ToMilliseconds()));
}

ZTEST(tcp_client, test_a_write_times_out_on_a_peer_that_doesnt_read)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient client(Delay);
    TcpClient connection;
    zassert_equal(client.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);

    zassert_equal(client.Write(sent), ReturnCode::Timeout);
}

ZTEST(tcp_client, test_a_lost_connection_isnt_a_timeout)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient client;
    TcpClient connection;
    zassert_equal(client.Connect(Server), ReturnCode::Success);
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);

    // The stack sends this again and again, then gives up.
    loopback_set_packet_drop_ratio(1);
    zassert_equal(client.Write(sent.Take(1)), ReturnCode::Success);

    auto start = Clock::GetUptime();
    auto rc = ReturnCode::Timeout;

    while(rc == ReturnCode::Timeout && Clock::GetUptime() - start < TimeSpan::FromSeconds(20))
    {
        auto began = Clock::GetUptime();
        rc = client.Read(received.Take(1), Delay);

        zassert_true(rc != ReturnCode::Timeout || Clock::GetUptime() - began >= Delay, "a timeout that didn't wait");
    }

    zassert_equal(rc, ReturnCode::Disconnected);
    zassert_equal(client.Read(received.Take(1), Delay), ReturnCode::Disconnected);
    zassert_equal(client.Write(sent.Take(1)), ReturnCode::Disconnected);
}
