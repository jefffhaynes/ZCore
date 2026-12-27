#include <atomic>
#include <zephyr/ztest.h>
#include "Cable.h"
#include "Peer.h"
#include "TcpListener.h"
#include "UdpClient.h"

using namespace ZCore;

namespace
{
    constexpr uint16_t Port = 9003;
    constexpr IPEndPoint Server(IPAddress::Loopback(), Port);
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(2);
    constexpr TimeSpan Delay = TimeSpan::FromMilliseconds(200);

    constexpr uint8_t Greeting[] = { 1, 2, 3 };

    ReturnCode Greet(TcpListener& listener)
    {
        TcpClient connection;

        auto rc = listener.Accept(connection, Patience);
        CHECK_RETURN_CODE(rc);

        return connection.Write(Greeting);
    }

    ReturnCode Connect(TcpClient& client)
    {
        Array<uint8_t, sizeof(Greeting)> received;

        auto rc = client.Connect(Server);
        CHECK_RETURN_CODE(rc);

        rc = client.Read(received, Patience);
        CHECK_RETURN_CODE(rc);

        return received.AsFixedSpan().SequenceEquals(Greeting) ? ReturnCode::Success : ReturnCode::InvalidData;
    }

    void PutCableIn(void*)
    {
        Cable::PutIn();
    }
}

ZTEST_SUITE(tcp_listener, nullptr, nullptr, nullptr, PutCableIn, nullptr);

ZTEST(tcp_listener, test_a_waiting_listener_outlasts_pulled_cables)
{
    // The second is above the stack's own threads.
    for(auto priority : { K_PRIO_PREEMPT(5), K_PRIO_COOP(0) })
    {
        TcpListener listener(Port);
        zassert_equal(listener.Start(), ReturnCode::Success);

        Peer peer([&]
        {
            k_thread_priority_set(k_current_get(), priority);
            return Greet(listener);
        });

        for(uint32_t pull = 0; pull < 3; pull++)
        {
            Clock::Sleep(Delay);
            Cable::PullOut();
            Cable::PutIn();
        }

        TcpClient client;
        zassert_equal(Connect(client), ReturnCode::Success);
        zassert_equal(peer.Join(), ReturnCode::Success);
    }
}

ZTEST(tcp_listener, test_a_listener_started_again_carries_on)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    // Waits in the backlog for Accept.
    TcpClient client;
    zassert_equal(client.Connect(Server), ReturnCode::Success);

    zassert_equal(listener.Start(), ReturnCode::Success);

    TcpClient connection;
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::Success);
}

ZTEST(tcp_listener, test_a_listener_recovers_at_the_next_accept)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    Cable::PullOut();
    Cable::PutIn();

    TcpClient nobody;
    auto start = Clock::GetUptime();
    zassert_equal(listener.Accept(nobody, Delay), ReturnCode::Timeout);

    auto waited = Clock::GetUptime() - start;
    zassert_true(waited >= Delay && waited < Delay * 2, "waited %d ms", static_cast<int>(waited.ToMilliseconds()));

    Peer peer([&]
    {
        return Greet(listener);
    });

    TcpClient client;
    zassert_equal(Connect(client), ReturnCode::Success);
    zassert_equal(peer.Join(), ReturnCode::Success);
}

ZTEST(tcp_listener, test_a_client_that_has_gone_is_no_error)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    {
        TcpClient hasty;
        zassert_equal(hasty.Connect(Server), ReturnCode::Success);
        zassert_equal(hasty.Write(Greeting), ReturnCode::Success);
    }

    Clock::Sleep(Delay);

    // Zephyr 4.5 still hands it over, with what it wrote. Before that it's passed over.
    TcpClient connection;
    auto rc = listener.Accept(connection, Delay);
    zassert_true(rc == ReturnCode::Success || rc == ReturnCode::Timeout, "%d", static_cast<int>(rc));

    Peer peer([&]
    {
        return Greet(listener);
    });

    TcpClient client;
    zassert_equal(Connect(client), ReturnCode::Success);
    zassert_equal(peer.Join(), ReturnCode::Success);
}

ZTEST(tcp_listener, test_a_listener_is_still_good_after_an_error)
{
    static Array<UdpClient, CONFIG_NET_MAX_CONTEXTS> others;

    TcpListener listener(Port);
    TcpClient client;
    TcpClient connection;
    zassert_equal(listener.Start(), ReturnCode::Success);
    zassert_equal(client.Connect(Server), ReturnCode::Success);

    auto opened = ReturnCode::Success;

    for(auto& other : others)
    {
        opened = opened == ReturnCode::Success ? other.Open() : opened;
    }

    auto rc = listener.Accept(connection, Delay);

    for(auto& other : others)
    {
        (void) other.Close();
    }

    zassert_not_equal(opened, ReturnCode::Success, "there were sockets left");
    zassert_true(rc != ReturnCode::Success && rc != ReturnCode::Timeout, "%d", static_cast<int>(rc));
    zassert_true(listener.IsOpen());

    Peer peer([&]
    {
        return Greet(listener);
    });

    TcpClient next;
    zassert_equal(Connect(next), ReturnCode::Success);
    zassert_equal(peer.Join(), ReturnCode::Success);
}

ZTEST(tcp_listener, test_a_listener_closed_by_another_thread_stays_closed)
{
    TcpListener listener(Port);
    zassert_equal(listener.Start(), ReturnCode::Success);

    Peer peer([&]
    {
        Clock::Sleep(Delay);
        return listener.Close();
    });

    TcpClient connection;
    zassert_equal(listener.Accept(connection, Patience), ReturnCode::InvalidState);
    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_false(listener.IsOpen());
}
