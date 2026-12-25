#pragma once

#include "Socket.h"

#if defined(CONFIG_NET_IPV4_IGMP)
#include "NetworkInterface.h"
#endif

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING)
#include <zephyr/net/ptp_time.h>
#include "Array.h"
#include "MemoryMarshal.h"
#include "Nullable.h"
#endif

#if !defined(CONFIG_NET_UDP)
#error "UdpClient needs CONFIG_NET_UDP"
#endif

class UdpClient : public Socket
{
public:
    // Receives on this port and sends from it. Port 0 leaves the choice to the stack.
    constexpr explicit UdpClient(uint16_t port = 0) : _port(port)
    {
    }

    ReturnCode Open()
    {
        auto rc = Socket::Open(SOCK_DGRAM, IPPROTO_UDP);
        CHECK_RETURN_CODE(rc);

        rc = Bind(IPEndPoint(IPAddress::Any(), _port));

        if(rc != ReturnCode::Success)
        {
            (void) Close();
            return rc;
        }

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING)
        // Has the stack keep the time a driver stamped a packet with, for the Receive that gives it. A
        // socket that refuses, as one that a modem provides may, gives no times and is no worse for it.
        uint8_t stamped = SOF_TIMESTAMPING_RX_HARDWARE;
        (void) zsock_setsockopt(GetDescriptor(), SOL_SOCKET, SO_TIMESTAMPING, &stamped, sizeof(stamped));
#endif

        return ReturnCode::Success;
    }

#if defined(CONFIG_NET_IPV4_IGMP)
    // Has a network interface join a multicast group, such as 239.1.2.3. Datagrams sent to the group and
    // this socket's port then arrive here, those that this device sends among them.
    //
    // The membership is the interface's rather than this socket's, which is how Zephyr keeps it: it lasts
    // until DropMulticastGroup, also once the socket has closed. Zephyr counts the joins from 4.4, and the
    // interface leaves the group with the last of as many drops. Zephyr 4.3 doesn't, and it leaves with
    // the first.
    //
    // InvalidArgument if `group` isn't a multicast address. OutOfMemory if the interface has no room for
    // another group: it has CONFIG_NET_IF_MCAST_IPV4_ADDR_COUNT, and Zephyr takes one for 224.0.0.1.
    ReturnCode JoinMulticastGroup(IPAddress group, NetworkInterface interface = NetworkInterface::GetDefault()) const
    {
        return SetMembership(IP_ADD_MEMBERSHIP, group, interface);
    }

    // Takes back a JoinMulticastGroup. NotFound if the interface isn't in the group.
    ReturnCode DropMulticastGroup(IPAddress group, NetworkInterface interface = NetworkInterface::GetDefault()) const
    {
        return SetMembership(IP_DROP_MEMBERSHIP, group, interface);
    }
#endif

    // One datagram, which must fit the interface's MTU: 1472 bytes on Ethernet.
    ReturnCode Send(Span<const uint8_t> datagram, IPEndPoint remoteEndPoint) const
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        auto address = NetworkHelper::ToNative(remoteEndPoint);
        auto sent = zsock_sendto(GetDescriptor(), datagram.GetData(), datagram.GetLength(), 0,
            reinterpret_cast<struct sockaddr*>(&address), sizeof(address));

        if(sent < 0)
        {
            return GetLastError();
        }

        return static_cast<uint32_t>(sent) == datagram.GetLength() ? ReturnCode::Success : ReturnCode::InvalidLength;
    }

    // One datagram. InvalidLength if it was longer than the buffer, which then holds its start.
    ReturnCode Receive(Span<uint8_t> buffer, uint32_t& received, IPEndPoint& remoteEndPoint, TimeSpan timeout) const
    {
        received = 0;

        auto rc = Wait(ZSOCK_POLLIN, timeout);
        CHECK_RETURN_CODE(rc);

        struct sockaddr_in address = {};
        socklen_t addressLength = sizeof(address);

        // With ZSOCK_MSG_TRUNC the result is the datagram's length, not what fitted.
        auto length = zsock_recvfrom(GetDescriptor(), buffer.GetData(), buffer.GetLength(),
            ZSOCK_MSG_DONTWAIT | ZSOCK_MSG_TRUNC, reinterpret_cast<struct sockaddr*>(&address), &addressLength);

        if(length < 0)
        {
            return errno == EAGAIN ? ReturnCode::Timeout : GetLastError();
        }

        remoteEndPoint = NetworkHelper::FromNative(address);

        return Fit(static_cast<uint32_t>(length), buffer, received);
    }

    ReturnCode Receive(Span<uint8_t> buffer, uint32_t& received, TimeSpan timeout) const
    {
        IPEndPoint remoteEndPoint;
        return Receive(buffer, received, remoteEndPoint, timeout);
    }

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING)
    // One datagram, and when its packet arrived: nanoseconds by the clock of the network interface it came
    // in through, which the interface's driver reads as the packet comes in. That is the interface's PTP
    // clock, which counts from whatever it was last set to, and not Clock's uptime.
    //
    // There's no time where the driver stamped no packet. Of Zephyr's Ethernet drivers only some do, and
    // only with their PTP clock enabled. Nor is there one for a datagram this device sent itself.
    //
    // Needs CONFIG_NET_PKT_TIMESTAMP.
    ReturnCode Receive(Span<uint8_t> buffer, uint32_t& received, IPEndPoint& remoteEndPoint,
        Nullable<int64_t>& timestamp, TimeSpan timeout) const
    {
        received = 0;
        timestamp.Clear();

        auto rc = Wait(ZSOCK_POLLIN, timeout);
        CHECK_RETURN_CODE(rc);

        struct sockaddr_in address = {};

        // The stack writes the time where it finds a header of no length, so the buffer starts as zeros,
        // which is how an Array starts.
        alignas(struct cmsghdr) TimestampMessage control;

        struct iovec data = {};
        data.iov_base = buffer.GetData();
        data.iov_len = buffer.GetLength();

        struct msghdr message = {};
        message.msg_name = &address;
        message.msg_namelen = sizeof(address);
        message.msg_iov = &data;
        message.msg_iovlen = 1;
        message.msg_control = control.GetData();
        message.msg_controllen = control.GetLength();

        // With ZSOCK_MSG_TRUNC the result is the datagram's length, not what fitted.
        auto length = zsock_recvmsg(GetDescriptor(), &message, ZSOCK_MSG_DONTWAIT | ZSOCK_MSG_TRUNC);

        if(length < 0)
        {
            return errno == EAGAIN ? ReturnCode::Timeout : GetLastError();
        }

        remoteEndPoint = NetworkHelper::FromNative(address);
        timestamp = ReadTimestamp(message, control);

        return Fit(static_cast<uint32_t>(length), buffer, received);
    }
#endif

private:
    uint16_t _port;

    // What receiving a datagram of `length` bytes into `buffer` comes to.
    static constexpr ReturnCode Fit(uint32_t length, Span<uint8_t> buffer, uint32_t& received)
    {
        if(length > buffer.GetLength())
        {
            received = buffer.GetLength();
            return ReturnCode::InvalidLength;
        }

        received = length;

        return ReturnCode::Success;
    }

#if defined(CONFIG_NET_IPV4_IGMP)
    // `option` is IP_ADD_MEMBERSHIP or IP_DROP_MEMBERSHIP.
    ReturnCode SetMembership(int option, IPAddress group, NetworkInterface interface) const
    {
        if(!IsOpen() || !interface.Exists())
        {
            return ReturnCode::InvalidState;
        }

        // The stack would report an address that's no group as an interface with no room for it.
        if(!group.IsMulticast())
        {
            return ReturnCode::InvalidArgument;
        }

        struct ip_mreqn membership = {};
        membership.imr_multiaddr = NetworkHelper::ToNative(group);
        membership.imr_ifindex = net_if_get_by_iface(interface.GetInterface());

        if(zsock_setsockopt(GetDescriptor(), IPPROTO_IP, option, &membership, sizeof(membership)) == 0)
        {
            return ReturnCode::Success;
        }

        // Zephyr 4.3 says so of a group the interface is in already, which is all that joining asks for.
        if(option == IP_ADD_MEMBERSHIP && errno == EALREADY)
        {
            return ReturnCode::Success;
        }

        return GetLastError();
    }
#endif

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING)
    // A control message with room for one time: the socket API's own layout, which is a header, padding,
    // and then the value.
    using TimestampMessage = Array<uint8_t, CMSG_SPACE(sizeof(struct net_ptp_time))>;

    // The time that `message` came with, if it came with one. `control` is its control buffer.
    static Nullable<int64_t> ReadTimestamp(const struct msghdr& message, const TimestampMessage& control)
    {
        // The header and its padding, which CMSG_LEN counts, come before the value.
        constexpr uint32_t ValueOffset = CMSG_LEN(0);

        auto header = CMSG_FIRSTHDR(&message);

        if(header == nullptr || header->cmsg_level != SOL_SOCKET || header->cmsg_type != SO_TIMESTAMPING
            || header->cmsg_len != CMSG_LEN(sizeof(struct net_ptp_time)))
        {
            return {};
        }

        // Copied out, as nothing aligns the value for reading where it is.
        struct net_ptp_time time = {};
        auto value = control.Skip(ValueOffset).Take(sizeof(time));

        if(value.CopyTo(MemoryMarshal::AsBytesUnsafe(time)) != ReturnCode::Success)
        {
            return {};
        }

        // A driver leaves the time at zero on a packet it didn't stamp, and some set every bit of the
        // seconds on one they couldn't.
        if((time.second == 0 && time.nanosecond == 0) || time.second >= NET_TIME_SEC_MAX)
        {
            return {};
        }

        return net_ptp_time_to_ns(&time);
    }
#endif
};
