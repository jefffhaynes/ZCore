#include <zephyr/ztest.h>
#include <zephyr/version.h>
#include "MemoryMarshal.h"
#include "UdpClient.h"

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

    // Bytes that all differ, so that the start of a datagram is told from the rest of it.
    constexpr Datagram Sent{ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };

    // From 4.4 Zephyr counts the joins of a group, and hands on a datagram for a group only while the
    // interface is in it. Zephyr 4.3 does neither.
    constexpr bool CountsJoins = ZEPHYR_VERSION_CODE >= ZEPHYR_VERSION(4, 4, 0);
    constexpr bool FiltersGroups = CountsJoins;

    bool IsInGroup(IPAddress group)
    {
        auto native = NetworkHelper::ToNative(group);
        auto interface = NetworkInterface::GetDefault().GetInterface();
        auto membership = net_if_ipv4_maddr_lookup(&native, &interface);

        return membership != nullptr && net_if_ipv4_maddr_is_joined(membership);
    }

    // A test that failed may have left the interface in its groups.
    void DropGroups(void*)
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

    // Sends a datagram in a packet that carries a time, as a packet that a driver stamped on arrival
    // does. A packet has room for one time, and the loopback interface hands a sent packet back as
    // received with the time it had, so the time to send it at serves. sendmsg takes that from a bound
    // socket as a control message, which is the socket API's own layout: the CMSG macros give it.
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

    // What a socket on Port receives next, and whether that's Sent or its start, from this device.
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
}

ZTEST_SUITE(udp_client, nullptr, nullptr, nullptr, DropGroups, nullptr);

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
