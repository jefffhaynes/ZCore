#include <utility>
#include <zephyr/ztest.h>
#include <zephyr/version.h>
#include "BufferShortage.h"
#include "Cable.h"
#include "DhcpServer.h"
#include "MemoryMarshal.h"
#include "Peer.h"
#include "TcpListener.h"
#include "UdpClient.h"

using namespace ZCore;

extern "C"
{
    // In WireDevice.c.
    struct net_if* wire_get_interface(void);
    int wire_send(const struct device* device, struct net_pkt* packet);
    int wire_get_time(const struct device* device, struct net_ptp_time* time);
}

namespace
{
    constexpr uint16_t Port = 9100;
    constexpr TimeSpan Patience = TimeSpan::FromMilliseconds(200);

    constexpr IPAddress Group(239, 1, 2, 3);
    constexpr IPAddress Other(239, 1, 2, 4);
    constexpr IPAddress Third(239, 1, 2, 5);

    // 2026-10-10 00:00:00.123456789 in nanoseconds since 1970: more digits than a double keeps.
    constexpr int64_t Arrival = 1791590400123456789;

    using Datagram = Array<uint8_t, 16>;

    constexpr Datagram Sent{ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };

    // Before 4.4 Zephyr doesn't count the joins of a group, and still hands on its datagrams after the last drop.
    constexpr bool CountsJoins = ZEPHYR_VERSION_CODE >= ZEPHYR_VERSION(4, 4, 0);
    constexpr bool FiltersGroups = CountsJoins;

    bool IsInGroup(IPAddress group)
    {
        auto native = NetworkHelper::ToNative(group);
        auto interface = NetworkInterface::GetDefault().GetInterface();
        auto membership = net_if_ipv4_maddr_lookup(&native, &interface);

        return membership != nullptr && net_if_ipv4_maddr_is_joined(membership);
    }

    constexpr IPAddress WireAddress(198, 51, 100, 1);
    constexpr IPAddress WireMask(255, 255, 255, 0);
    constexpr IPEndPoint Beyond(IPAddress(198, 51, 100, 2), Port);

    constexpr int64_t Departure = Arrival + 1000;
    constexpr int64_t StrayDeparture = Arrival + 2000;
    constexpr int64_t LateDeparture = Arrival + 3000;

    // The driver of a second network interface, which takes the time a packet left if the packet asks, as an
    // Ethernet driver with a PTP clock does. What's sent through it arrives nowhere, but at a
    // DhcpServer that's on.
    struct Wire
    {
        uint32_t Carried = 0;
        uint32_t Asked = 0;

        // Around the time of a packet that asked, the driver gives those of packets no socket sent, as it does for
        // PTP's.
        bool HasStrays = false;

        // How long after sending a packet the driver gives its time, which is what the clock says as it's sent.
        TimeSpan Delay = TimeSpan::Zero();

        // What the interface's PTP clock says.
        int64_t Now = 0;

        static NetworkInterface GetInterface()
        {
            return NetworkInterface(wire_get_interface());
        }

        static void Stamp(struct net_pkt* packet, int64_t time)
        {
            auto stamp = ns_to_net_ptp_time(time);
            net_pkt_set_timestamp(packet, &stamp);
            net_if_add_tx_timestamp(packet);
        }

        static void StampStray(struct net_if* interface)
        {
            auto stray = net_pkt_alloc_on_iface(interface, K_NO_WAIT);

            if(stray != nullptr)
            {
                Stamp(stray, StrayDeparture);
                net_pkt_unref(stray);
            }
        }
    };

    Wire wire;

    struct Stamping
    {
        struct k_work_delayable Work;
        struct net_pkt* Packet = nullptr;
        int64_t Time = 0;

        void Start(struct net_pkt* packet, int64_t time, TimeSpan delay)
        {
            Packet = net_pkt_ref(packet);
            Time = time;
            k_work_init_delayable(&Work, Run);
            k_work_schedule(&Work, TimeHelper::ToTimeout(delay));
        }

        static void Run(struct k_work* work)
        {
            auto stamping = CONTAINER_OF(k_work_delayable_from_work(work), Stamping, Work);
            Wire::Stamp(stamping->Packet, stamping->Time);
            net_pkt_unref(std::exchange(stamping->Packet, nullptr));
        }
    };

    // One for each packet that can be waiting for its time.
    Array<Stamping, 2> stampings;

    // A test that failed may have left the interface in its groups.
    void DropGroups()
    {
        constexpr uint32_t MostJoins = 2;
        UdpClient socket;

        if(socket.Open() != ReturnCode::Success)
        {
            return;
        }

        for(auto group : { Group, Other, Third })
        {
            for(uint32_t join = 0; join < MostJoins; join++)
            {
                (void) socket.DropMulticastGroup(group);
            }
        }
    }

    // The loopback interface hands a sent packet back as received with the time it had, so this sets the time to send
    // it at, which sendmsg takes from a bound socket as a control message.
    ReturnCode SendStamped(Span<const uint8_t> datagram, IPEndPoint destination, int64_t time)
    {
        alignas(struct cmsghdr) Array<uint8_t, CMSG_SPACE(sizeof(time))> control;

        auto rc = MemoryMarshal::AsConstBytes(time).CopyTo(control.Skip(CMSG_LEN(0)));
        CHECK_RETURN_CODE(rc);

        auto descriptor = zsock_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

        if(descriptor < 0)
        {
            return ErrorConverter::Convert(-errno);
        }

        auto from = NetworkHelper::ToNative(IPEndPoint(IPAddress::Any(), 0));
        auto to = NetworkHelper::ToNative(destination);
        int enabled = 1;

        // The API has no const for what it only reads.
        struct iovec data = {};
        data.iov_base = const_cast<uint8_t*>(datagram.GetData());
        data.iov_len = datagram.GetLength();

        struct msghdr message = {};
        message.msg_name = &to;
        message.msg_namelen = sizeof(to);
        message.msg_iov = &data;
        message.msg_iovlen = 1;
        message.msg_control = control.GetData();
        message.msg_controllen = control.GetLength();

        auto header = CMSG_FIRSTHDR(&message);
        header->cmsg_len = CMSG_LEN(sizeof(time));
        header->cmsg_level = SOL_SOCKET;
        header->cmsg_type = SCM_TXTIME;

        auto failed = zsock_bind(descriptor, reinterpret_cast<struct sockaddr*>(&from), sizeof(from)) < 0
            || zsock_setsockopt(descriptor, SOL_SOCKET, SO_TXTIME, &enabled, sizeof(enabled)) < 0
            || zsock_sendmsg(descriptor, &message, 0) < 0;

        rc = failed ? ErrorConverter::Convert(-errno) : ReturnCode::Success;

        (void) zsock_close(descriptor);

        return rc;
    }

    struct Reception
    {
        UdpClient Receiver{ Port };
        Datagram Buffer;
        uint32_t Length = 0;
        IPEndPoint From;
        Nullable<int64_t> Timestamp;

        ReturnCode Receive()
        {
            return Receiver.Receive(Buffer, Length, From, Patience);
        }

        ReturnCode ReceiveStamped(uint32_t room = Sent.GetLength())
        {
            return Receiver.Receive(Buffer.Take(room), Length, From, Timestamp, Patience);
        }

        bool IsSent() const
        {
            return Buffer.Take(Length).SequenceEquals(Sent.Take(Length)) && From.Address == IPAddress::Loopback();
        }
    };

    void SetUp(void*)
    {
        wire = {};
    }

    void CleanUp(void*)
    {
        Cable::PutIn();

        auto address = NetworkHelper::ToNative(WireAddress);

        DropGroups();
        net_if_ipv4_addr_rm(Wire::GetInterface().GetInterface(), &address);
    }
}

int wire_send(const struct device*, struct net_pkt* packet)
{
    wire.Carried++;
    DhcpServer::Receive(packet);

    if(!net_pkt_is_tx_timestamping(packet))
    {
        return 0;
    }

    wire.Asked++;

    if(wire.Delay > TimeSpan::Zero())
    {
        for(auto& stamping : stampings)
        {
            if(stamping.Packet == nullptr)
            {
                stamping.Start(packet, wire.Now, wire.Delay);
                return 0;
            }
        }

        return -EBUSY;
    }

    if(wire.HasStrays)
    {
        Wire::StampStray(net_pkt_iface(packet));
    }

    Wire::Stamp(packet, Departure);

    if(wire.HasStrays)
    {
        Wire::StampStray(net_pkt_iface(packet));
    }

    return 0;
}

int wire_get_time(const struct device*, struct net_ptp_time* time)
{
    *time = ns_to_net_ptp_time(wire.Now);
    return 0;
}

ZTEST_SUITE(udp_client, nullptr, nullptr, SetUp, CleanUp, nullptr);

ZTEST(udp_client, test_a_group_is_joined_until_dropped)
{
    Reception reception;
    UdpClient sender;

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);
    zassert_false(IsInGroup(Group));

    zassert_equal(reception.Receiver.JoinMulticastGroup(Group), ReturnCode::Success);
    zassert_true(IsInGroup(Group));
    zassert_false(IsInGroup(Other));

    zassert_equal(sender.Send(Sent, IPEndPoint(Group, Port)), ReturnCode::Success);
    zassert_equal(reception.Receive(), ReturnCode::Success);
    zassert_equal(reception.Length, Sent.GetLength());
    zassert_true(reception.IsSent());
    zassert_equal(reception.Receive(), ReturnCode::Timeout, "the datagram arrived twice");

    zassert_equal(reception.Receiver.DropMulticastGroup(Group), ReturnCode::Success);
    zassert_false(IsInGroup(Group));

    if(FiltersGroups)
    {
        zassert_equal(sender.Send(Sent, IPEndPoint(Group, Port)), ReturnCode::Success);
        zassert_equal(reception.Receive(), ReturnCode::Timeout, "a datagram for a group that was dropped");
    }
}

ZTEST(udp_client, test_a_group_can_be_joined_again)
{
    UdpClient socket;

    zassert_equal(socket.Open(), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Group), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Group), ReturnCode::Success);

    zassert_equal(socket.DropMulticastGroup(Group), ReturnCode::Success);
    zassert_equal(IsInGroup(Group), CountsJoins);

    zassert_equal(socket.DropMulticastGroup(Group), CountsJoins ? ReturnCode::Success : ReturnCode::NotFound);
    zassert_false(IsInGroup(Group));
    zassert_equal(socket.DropMulticastGroup(Group), ReturnCode::NotFound);
}

ZTEST(udp_client, test_a_membership_outlasts_its_socket)
{
    UdpClient first;
    UdpClient second;

    zassert_equal(first.Open(), ReturnCode::Success);
    zassert_equal(first.JoinMulticastGroup(Group), ReturnCode::Success);
    zassert_equal(first.Close(), ReturnCode::Success);
    zassert_true(IsInGroup(Group));

    zassert_equal(second.Open(), ReturnCode::Success);
    zassert_equal(second.DropMulticastGroup(Group), ReturnCode::Success);
    zassert_false(IsInGroup(Group));
}

ZTEST(udp_client, test_an_interface_has_room_for_so_many_groups)
{
    UdpClient socket;

    zassert_equal(socket.Open(), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Group), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Other), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Third), ReturnCode::OutOfMemory);
    zassert_equal(socket.DropMulticastGroup(Third), ReturnCode::NotFound);

    zassert_equal(socket.DropMulticastGroup(Other), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Third), ReturnCode::Success);
    zassert_true(IsInGroup(Group) && IsInGroup(Third));
}

ZTEST(udp_client, test_a_group_is_joined_without_a_cable)
{
    UdpClient socket;

    zassert_equal(socket.Open(), ReturnCode::Success);
    Cable::PullOut();

    zassert_equal(socket.JoinMulticastGroup(Group), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Other), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Third), ReturnCode::OutOfMemory);

    Cable::PutIn();
    zassert_true(IsInGroup(Group) && IsInGroup(Other));
    zassert_equal(socket.DropMulticastGroup(Group), ReturnCode::Success);
    zassert_false(IsInGroup(Group));
}

ZTEST(udp_client, test_only_an_open_socket_joins_and_only_a_group)
{
    UdpClient socket;
    IPAddress host(192, 0, 2, 1);

    zassert_equal(socket.JoinMulticastGroup(Group), ReturnCode::InvalidState);
    zassert_equal(socket.DropMulticastGroup(Group), ReturnCode::InvalidState);

    zassert_equal(socket.Open(), ReturnCode::Success);
    zassert_equal(socket.JoinMulticastGroup(Group, NetworkInterface(nullptr)), ReturnCode::InvalidState);
    zassert_equal(socket.JoinMulticastGroup(host), ReturnCode::InvalidArgument);
    zassert_equal(socket.DropMulticastGroup(host), ReturnCode::InvalidArgument);
    zassert_equal(socket.JoinMulticastGroup(IPAddress::Broadcast()), ReturnCode::InvalidArgument);
    zassert_false(IsInGroup(Group));
}

ZTEST(udp_client, test_a_stamped_packet_gives_its_time)
{
    Reception reception;

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(SendStamped(Sent, IPEndPoint(IPAddress::Loopback(), Port), Arrival), ReturnCode::Success);

    zassert_equal(reception.ReceiveStamped(), ReturnCode::Success);
    zassert_equal(reception.Length, Sent.GetLength());
    zassert_true(reception.IsSent());
    zassert_true(reception.Timestamp == Arrival, "the time was %lld",
        static_cast<long long>(reception.Timestamp.GetValueOrDefault()));
}

ZTEST(udp_client, test_a_packet_nobody_stamped_gives_no_time)
{
    Reception reception;
    UdpClient sender;

    reception.Timestamp = Arrival;

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);
    zassert_equal(sender.Send(Sent, IPEndPoint(IPAddress::Loopback(), Port)), ReturnCode::Success);

    zassert_equal(reception.ReceiveStamped(), ReturnCode::Success);
    zassert_equal(reception.Length, Sent.GetLength());
    zassert_true(reception.IsSent());
    zassert_false(reception.Timestamp.HasValue());
}

ZTEST(udp_client, test_a_packet_for_a_group_gives_its_time)
{
    Reception reception;

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(reception.Receiver.JoinMulticastGroup(Group), ReturnCode::Success);
    zassert_equal(SendStamped(Sent, IPEndPoint(Group, Port), Arrival), ReturnCode::Success);

    zassert_equal(reception.ReceiveStamped(), ReturnCode::Success);
    zassert_true(reception.IsSent());
    zassert_true(reception.Timestamp == Arrival);
}

ZTEST(udp_client, test_a_long_datagram_gives_its_start_and_its_time)
{
    constexpr uint32_t Room = 10;
    Reception reception;

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(SendStamped(Sent, IPEndPoint(IPAddress::Loopback(), Port), Arrival), ReturnCode::Success);

    zassert_equal(reception.ReceiveStamped(Room), ReturnCode::InvalidLength);
    zassert_equal(reception.Length, Room);
    zassert_true(reception.IsSent());
    zassert_true(reception.Timestamp == Arrival);
}

ZTEST(udp_client, test_no_datagram_gives_no_time)
{
    Reception reception;

    reception.Timestamp = Arrival;
    reception.Length = 1;

    zassert_equal(reception.ReceiveStamped(), ReturnCode::InvalidState);
    zassert_false(reception.Timestamp.HasValue());

    reception.Timestamp = Arrival;

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(reception.ReceiveStamped(), ReturnCode::Timeout);
    zassert_equal(reception.Length, 0);
    zassert_false(reception.Timestamp.HasValue());
}

ZTEST(udp_client, test_multicast_loopback_can_be_turned_off)
{
    Reception reception;
    UdpClient sender;

    zassert_equal(sender.SetMulticastLoopback(false), ReturnCode::InvalidState);

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(reception.Receiver.JoinMulticastGroup(Group), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    zassert_equal(sender.SetMulticastLoopback(false), ReturnCode::Success);
    zassert_equal(sender.Send(Sent, IPEndPoint(Group, Port)), ReturnCode::Success);
    zassert_equal(reception.Receive(), ReturnCode::Timeout, "the datagram came back");

    zassert_equal(sender.SetMulticastLoopback(true), ReturnCode::Success);
    zassert_equal(sender.Send(Sent, IPEndPoint(Group, Port)), ReturnCode::Success);
    zassert_equal(reception.Receive(), ReturnCode::Success);
    zassert_true(reception.IsSent());
}

ZTEST(udp_client, test_a_wait_for_two_sockets_says_which_has_a_datagram)
{
    Reception reception;
    UdpClient other(Port + 1);
    UdpClient sender;
    uint32_t ready = 1;

    zassert_equal(Socket::WaitForAny(ready, Patience, reception.Receiver, other), ReturnCode::InvalidState);
    zassert_equal(ready, 0);

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(other.Open(), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    auto start = Clock::GetUptime();

    zassert_equal(Socket::WaitForAny(ready, Patience, reception.Receiver, other), ReturnCode::Timeout);
    zassert_equal(ready, 0);
    zassert_true(Clock::GetUptime() - start >= Patience);

    zassert_equal(sender.Send(Sent, IPEndPoint(IPAddress::Loopback(), Port + 1)), ReturnCode::Success);
    zassert_equal(Socket::WaitForAny(ready, Patience, reception.Receiver, other), ReturnCode::Success);
    zassert_equal(ready, 0b10);

    zassert_equal(sender.Send(Sent, IPEndPoint(IPAddress::Loopback(), Port)), ReturnCode::Success);
    zassert_equal(Socket::WaitForAny(ready, Patience, reception.Receiver, other), ReturnCode::Success);
    zassert_equal(ready, 0b11);

    zassert_equal(reception.Receive(), ReturnCode::Success);
    zassert_equal(Socket::WaitForAny(ready, Patience, other, reception.Receiver), ReturnCode::Success);
    zassert_equal(ready, 0b01);
}

ZTEST(udp_client, test_a_wait_takes_sockets_of_any_kind)
{
    constexpr uint16_t ListenerPort = Port + 2;
    UdpClient datagrams(Port);
    TcpListener listener(ListenerPort);
    TcpClient client;
    uint32_t ready = 0;

    zassert_equal(datagrams.Open(), ReturnCode::Success);
    zassert_equal(listener.Start(), ReturnCode::Success);
    zassert_equal(Socket::WaitForAny(ready, TimeSpan::Zero(), datagrams, listener), ReturnCode::Timeout);

    zassert_equal(client.Connect(IPEndPoint(IPAddress::Loopback(), ListenerPort)), ReturnCode::Success);
    zassert_equal(Socket::WaitForAny(ready, Patience, datagrams, listener), ReturnCode::Success);
    zassert_equal(ready, 0b10);
}

ZTEST(udp_client, test_a_sent_packet_gives_when_it_left)
{
    UdpClient sender;
    Nullable<int64_t> timestamp;

    zassert_equal(Wire::GetInterface().SetAddress(WireAddress, WireMask), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    zassert_equal(sender.Send(Sent, Beyond, timestamp, Patience), ReturnCode::Success);
    zassert_true(timestamp == Departure, "the time was %lld", static_cast<long long>(timestamp.GetValueOrDefault()));
    zassert_equal(wire.Asked, 1);

    // Only that packet asks.
    zassert_equal(sender.Send(Sent, Beyond), ReturnCode::Success);
    Clock::Sleep(Patience);
    zassert_equal(wire.Carried, 2);
    zassert_equal(wire.Asked, 1);
}

ZTEST(udp_client, test_another_packet_s_time_isnt_taken)
{
    UdpClient sender;
    Nullable<int64_t> timestamp;

    wire.HasStrays = true;

    zassert_equal(Wire::GetInterface().SetAddress(WireAddress, WireMask), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    zassert_equal(sender.Send(Sent, Beyond, timestamp, Patience), ReturnCode::Success);
    zassert_true(timestamp == Departure, "the time was %lld", static_cast<long long>(timestamp.GetValueOrDefault()));
}

ZTEST(udp_client, test_a_send_waits_for_the_time)
{
    UdpClient sender;
    Nullable<int64_t> timestamp;

    wire.Delay = Patience / 2;
    wire.Now = LateDeparture;

    zassert_equal(Wire::GetInterface().SetAddress(WireAddress, WireMask), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    auto start = Clock::GetUptime();

    zassert_equal(sender.Send(Sent, Beyond, timestamp, Patience), ReturnCode::Success);
    zassert_true(timestamp == LateDeparture);

    auto waited = Clock::GetUptime() - start;
    zassert_true(waited >= wire.Delay && waited < Patience);
}

ZTEST(udp_client, test_a_time_that_comes_too_late_is_dropped)
{
    UdpClient sender;
    Nullable<int64_t> timestamp;

    wire.Delay = Patience * 2;
    wire.Now = LateDeparture;

    zassert_equal(Wire::GetInterface().SetAddress(WireAddress, WireMask), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    zassert_equal(sender.Send(Sent, Beyond, timestamp, Patience), ReturnCode::Success);
    zassert_false(timestamp.HasValue());

    Clock::Sleep(wire.Delay);

    // The loopback interface gives no time, so one here would be the late one.
    zassert_equal(sender.Send(Sent, IPEndPoint(IPAddress::Loopback(), Port), timestamp, Patience), ReturnCode::Success);
    zassert_false(timestamp.HasValue());
}

ZTEST(udp_client, test_a_time_that_comes_too_late_isnt_the_next_packet_s)
{
    UdpClient sender;
    Nullable<int64_t> timestamp;

    zassert_equal(Wire::GetInterface().SetAddress(WireAddress, WireMask), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    wire.Delay = Patience * 3 / 2;
    wire.Now = Departure;
    zassert_equal(sender.Send(Sent, Beyond, timestamp, Patience), ReturnCode::Success);
    zassert_false(timestamp.HasValue());

    // The first packet's time comes while this waits, and then this one's.
    wire.Delay = Patience * 3 / 4;
    wire.Now = LateDeparture;
    zassert_equal(sender.Send(Sent, Beyond, timestamp, Patience), ReturnCode::Success);
    zassert_true(timestamp == LateDeparture, "the time was %lld", static_cast<long long>(timestamp.GetValueOrDefault()));
}

ZTEST(udp_client, test_a_driver_that_takes_no_time_gives_none)
{
    Reception reception;
    UdpClient sender;
    Nullable<int64_t> timestamp = Departure;

    zassert_equal(sender.Send(Sent, Beyond, timestamp, Patience), ReturnCode::InvalidState);
    zassert_false(timestamp.HasValue());

    timestamp = Departure;

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    auto start = Clock::GetUptime();

    zassert_equal(sender.Send(Sent, IPEndPoint(IPAddress::Loopback(), Port), timestamp, Patience), ReturnCode::Success);
    zassert_false(timestamp.HasValue());
    zassert_true(Clock::GetUptime() - start >= Patience);

    zassert_equal(reception.Receive(), ReturnCode::Success);
    zassert_true(reception.IsSent());
}

ZTEST(udp_client, test_a_send_waits_for_buffers_as_long_as_its_told)
{
    // The stack's own wait for one at each try.
    constexpr TimeSpan Try = TimeSpan::FromSeconds(1);
    constexpr TimeSpan Timeout = TimeSpan::FromSeconds(2);

    Reception reception;
    UdpClient sender;
    IPEndPoint receiver(IPAddress::Loopback(), Port);

    zassert_equal(reception.Receiver.Open(), ReturnCode::Success);
    zassert_equal(sender.Open(), ReturnCode::Success);

    BufferShortage shortage;

    auto start = Clock::GetUptime();
    zassert_equal(sender.Send(Sent, receiver, Timeout), ReturnCode::Timeout);

    auto waited = Clock::GetUptime() - start;
    zassert_true(waited >= Timeout && waited <= Timeout + Try, "waited %d ms", static_cast<int>(waited.ToMilliseconds()));

    Peer peer([&]
    {
        Clock::Sleep(Timeout / 2);
        shortage.End();

        return ReturnCode::Success;
    });

    zassert_equal(sender.Send(Sent, receiver, Timeout), ReturnCode::Success);
    zassert_equal(peer.Join(), ReturnCode::Success);
    zassert_equal(reception.Receive(), ReturnCode::Success);
    zassert_true(reception.IsSent());

    static Array<uint8_t, 2000> tooLong;
    zassert_equal(sender.Send(tooLong, receiver), ReturnCode::OutOfMemory, "more buffers wouldn't help");
}
