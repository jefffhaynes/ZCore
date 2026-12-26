#include <atomic>
#include <zephyr/net/loopback.h>
#include <zephyr/version.h>
#include <zephyr/ztest.h>
#include "BufferShortage.h"
#include "Clock.h"
#include "Crc.h"
#include "NetworkInterface.h"
#include "Peer.h"
#include "Streams/BoundedInputStream.h"
#include "Streams/CrcInputStream.h"
#include "Streams/MemoryStream.h"
#include "Streams/StreamReader.h"
#include "TcpListener.h"

using namespace ZCore;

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

    struct Pair
    {
        TcpListener Listener{ Port };
        TcpClient Client;
        TcpClient Connection;

        ReturnCode Open()
        {
            auto rc = Listener.Start();
            CHECK_RETURN_CODE(rc);

            rc = Client.Connect(Server);
            CHECK_RETURN_CODE(rc);

            return Listener.Accept(Connection, Patience);
        }
    };

    class CountingStream : public InputStream
    {
    public:
        uint32_t Reads = 0;

        explicit CountingStream(InputStream& stream) : _stream(stream)
        {
        }

        ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
        {
            Reads++;
            return _stream.Read(data, read);
        }

        using InputStream::Read;

        bool IsEndOfStream() override
        {
            return _stream.IsEndOfStream();
        }

        ReturnCode WaitForData(TimeSpan timeout) const override
        {
            return _stream.WaitForData(timeout);
        }

    private:
        InputStream& _stream;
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
    zassert_equal(client.SetSendBufferSize(1000), ReturnCode::InvalidState);

    uint32_t written = 1;
    zassert_equal(client.Write(sent, written), ReturnCode::InvalidState);
    zassert_equal(written, 0);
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

ZTEST(tcp_client, test_a_write_can_be_bounded_as_a_whole)
{
    constexpr uint32_t PieceLength = 1000;

    // Never quiet for as long as Delay, and too slow to take everything in that time.
    constexpr TimeSpan Pause = TimeSpan::FromMilliseconds(100);

    Pair pair;
    zassert_equal(pair.Open(), ReturnCode::Success);

    std::atomic<bool> isDone = false;

    Peer peer([&]
    {
        auto rc = ReturnCode::Success;

        while(rc == ReturnCode::Success && !isDone)
        {
            rc = pair.Connection.Read(received.Take(PieceLength), Patience);
            Clock::Sleep(Pause);
        }

        return rc;
    });

    static Array<uint8_t, LongLength * 4> message;

    auto start = Clock::GetUptime();
    auto rc = pair.Client.Write(message, Delay);
    auto waited = Clock::GetUptime() - start;

    isDone = true;
    zassert_equal(peer.Join(), ReturnCode::Success);

    zassert_equal(rc, ReturnCode::Timeout);
    zassert_true(waited >= Delay && waited < Delay + Pause, "waited %d ms", static_cast<int>(waited.ToMilliseconds()));
}

ZTEST(tcp_client, test_a_quiet_stream_is_waited_for_asleep)
{
    Pair pair;
    zassert_equal(pair.Open(), ReturnCode::Success);

    CountingStream counted(pair.Client);
    BoundedInputStream stream(counted, LongLength);

    auto start = Clock::GetUptime();
    zassert_equal(stream.Read(received.Take(1), Delay), ReturnCode::Timeout);
    zassert_true(Clock::GetUptime() - start >= Delay);
    zassert_equal(counted.Reads, 1);

    MemoryStream copied(received.AsSpan());

    Peer peer([&]
    {
        Clock::Sleep(Delay / 2);
        return pair.Connection.Write(sent.Take(3));
    });

    counted.Reads = 0;
    zassert_equal(stream.CopyTo(copied, Delay), ReturnCode::Timeout);
    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_true(received.Take(3).SequenceEquals(sent.Take(3)));
    zassert_true(counted.Reads <= 3, "read %u times", counted.Reads);
}

ZTEST(tcp_client, test_a_copy_that_was_cut_short_is_an_error)
{
    constexpr uint32_t Arrived = 200;
    constexpr uint32_t Promised = 1000;

    for(bool hasLength : { false, true })
    {
        Pair pair;
        zassert_equal(pair.Open(), ReturnCode::Success);
        zassert_equal(pair.Connection.Write(sent.Take(Arrived)), ReturnCode::Success);
        zassert_equal(pair.Connection.Close(), ReturnCode::Success);

        received.Fill(0);
        MemoryStream copied(received.AsSpan());
        BoundedInputStream body(pair.Client, Promised);
        Crc8<> crc;
        CrcInputStream stream(body, crc);

        zassert_equal(hasLength ? stream.CopyTo(copied, Promised, Patience) : stream.CopyTo(copied, Patience),
            ReturnCode::Disconnected);
        zassert_equal(body.GetAvailable(), Promised - Arrived);
        zassert_true(received.Take(Arrived).SequenceEquals(sent.Take(Arrived)), "not all that arrived was passed on");
    }
}

ZTEST(tcp_client, test_keep_alive_notices_a_peer_that_vanished)
{
    constexpr TimeSpan Second = TimeSpan::FromSeconds(1);

    TcpClient closed;
    zassert_equal(closed.SetKeepAlive(Second, Second, 2), ReturnCode::InvalidState);

    Pair pair;
    zassert_equal(pair.Open(), ReturnCode::Success);
    zassert_equal(pair.Client.SetKeepAlive(Second, TimeSpan::Zero(), 2), ReturnCode::InvalidArgument);
    zassert_equal(pair.Client.SetKeepAlive(Delay, Second, 2), ReturnCode::Success);

    // A peer that answers is kept.
    zassert_equal(pair.Client.Read(received.Take(1), Second * 5), ReturnCode::Timeout);

    loopback_set_packet_drop_ratio(1);
    zassert_equal(pair.Client.Read(received.Take(1), Second * 5), ReturnCode::Disconnected);
}

ZTEST(tcp_client, test_a_write_can_take_only_what_there_is_room_for)
{
    Pair pair;
    zassert_equal(pair.Open(), ReturnCode::Success);

    uint32_t total = 0;
    uint32_t written = 0;
    auto start = Clock::GetUptime();
    zassert_equal(pair.Client.Write(sent, total), ReturnCode::Success);
    zassert_true(total > 0 && total < LongLength, "took %u", total);

    // Until the peer's window is full too.
    do
    {
        zassert_equal(pair.Client.Write(sent.Skip(total), written), ReturnCode::Success);
        total += written;
    }
    while(written > 0);

    zassert_true(total < LongLength, "took %u", total);
    zassert_true(Clock::GetUptime() - start < TimeSpan::FromMilliseconds(5), "it waited");

    Peer peer([&]
    {
        return pair.Connection.Read(received, Patience);
    });

    while(total < LongLength && Clock::GetUptime() - start < Patience)
    {
        Clock::Sleep(TimeSpan::FromMilliseconds(1));
        zassert_equal(pair.Client.Write(sent.Skip(total), written), ReturnCode::Success);
        total += written;
    }

    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "something else arrived, or in another order");
}

ZTEST(tcp_client, test_a_write_of_what_there_is_room_for_reports_a_lost_connection)
{
    Pair pair;
    zassert_equal(pair.Open(), ReturnCode::Success);
    zassert_equal(pair.Connection.Close(), ReturnCode::Success);

    auto rc = ReturnCode::Success;

    for(uint32_t i = 0; i < 100 && rc == ReturnCode::Success; i++)
    {
        uint32_t written = 0;
        rc = pair.Client.Write(sent.Take(1), written);
        Clock::Sleep(TimeSpan::FromMilliseconds(10));
    }

    zassert_equal(rc, ReturnCode::Disconnected);
}

ZTEST(tcp_client, test_a_shortage_of_buffers_holds_up_a_write_only_briefly)
{
    Pair pair;
    zassert_equal(pair.Open(), ReturnCode::Success);

    BufferShortage shortage;
    uint32_t written = 1;

    auto start = Clock::GetUptime();
    zassert_equal(pair.Client.Write(sent.Take(3), written), ReturnCode::Success);
    zassert_equal(written, 0);
    zassert_true(Clock::GetUptime() - start <= TimeSpan::FromMilliseconds(CONFIG_NET_TCP_PKT_ALLOC_TIMEOUT + 10));

    shortage.End();
    zassert_equal(pair.Client.Write(sent.Take(3), written), ReturnCode::Success);
    zassert_equal(written, 3);
    zassert_equal(pair.Connection.Read(received.Take(3), Patience), ReturnCode::Success);
    zassert_true(received.Take(3).SequenceEquals(sent.Take(3)));
}

ZTEST(tcp_client, test_what_a_connection_queues_can_be_limited)
{
    constexpr uint32_t Limit = 1000;

    Pair pair;
    zassert_equal(pair.Open(), ReturnCode::Success);
    zassert_equal(pair.Client.SetSendBufferSize(0), ReturnCode::OutOfRange);
    zassert_equal(pair.Client.SetSendBufferSize(65536), ReturnCode::OutOfRange);
    zassert_equal(pair.Client.SetSendBufferSize(Limit), ReturnCode::Success);

    // The answer to this puts the limit into force.
    zassert_equal(pair.Client.Write(sent.Take(1)), ReturnCode::Success);
    zassert_equal(pair.Connection.Read(received.Take(1), Patience), ReturnCode::Success);
    Clock::Sleep(Delay);

    // Nothing is acknowledged, so all of it stays queued.
    loopback_set_packet_drop_ratio(1);
    uint32_t total = 1;
    uint32_t written = 0;

    do
    {
        zassert_equal(pair.Client.Write(sent.Skip(total), written), ReturnCode::Success);
        total += written;
    }
    while(written > 0);

    zassert_equal(total, 1 + Limit);
    loopback_set_packet_drop_ratio(0);

    Peer peer([&]
    {
        return pair.Connection.Read(received.Skip(1), Patience);
    });

    zassert_equal(pair.Client.Write(sent.Skip(total)), ReturnCode::Success);
    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_true(received.SequenceEquals(sent), "something else arrived, or in another order");
}
