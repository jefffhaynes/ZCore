#pragma once

#include <algorithm>
#include "Clock.h"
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

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING) && defined(CONFIG_NET_PKT_TIMESTAMP_THREAD)
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_pkt.h>
#include "Lock.h"
#include "Semaphore.h"

#if defined(CONFIG_PTP_CLOCK) && defined(CONFIG_NET_L2_ETHERNET)
#include <zephyr/drivers/ptp_clock.h>
#include <zephyr/net/ethernet.h>
#endif
#endif

#if !defined(CONFIG_NET_UDP)
#error "UdpClient needs CONFIG_NET_UDP"
#endif

namespace ZCore
{

class UdpClient : public Socket
{
public:
    // Port 0 leaves the choice to the stack.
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
        // For the Receive that gives a timestamp.
        SetTimestamping(SOF_TIMESTAMPING_RX_HARDWARE);
#endif

        return ReturnCode::Success;
    }

    // Whether this device receives what this socket sends to a group it is in, as it does unless this says not.
    ReturnCode SetMulticastLoopback(bool enabled) const
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        int value = enabled ? 1 : 0;
        auto err = zsock_setsockopt(GetDescriptor(), IPPROTO_IP, IP_MULTICAST_LOOP, &value, sizeof(value));

        return err < 0 ? GetLastError() : ReturnCode::Success;
    }

#if defined(CONFIG_NET_IPV4_IGMP)
    // The membership is the interface's rather than this socket's, and lasts until DropMulticastGroup. Before Zephyr
    // 4.4 joins aren't counted, and the first drop ends it.
    ReturnCode JoinMulticastGroup(IPAddress group, NetworkInterface interface = NetworkInterface::GetDefault()) const
    {
        return SetMembership(IP_ADD_MEMBERSHIP, group, interface);
    }

    ReturnCode DropMulticastGroup(IPAddress group, NetworkInterface interface = NetworkInterface::GetDefault()) const
    {
        return SetMembership(IP_DROP_MEMBERSHIP, group, interface);
    }
#endif

    // A datagram must fit the interface's MTU: 1472 bytes on Ethernet. While the stack is out of buffers this waits for
    // `timeout`, and up to a second longer, which is how long the stack itself waits at each try.
    ReturnCode Send(Span<const uint8_t> datagram, IPEndPoint remoteEndPoint, TimeSpan timeout = DefaultSendTimeout) const
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        auto address = NetworkHelper::ToNative(remoteEndPoint);
        auto start = Clock::GetUptime();

        while(true)
        {
            auto sent = zsock_sendto(GetDescriptor(), datagram.GetData(), datagram.GetLength(), ZSOCK_MSG_DONTWAIT,
                reinterpret_cast<struct sockaddr*>(&address), sizeof(address));

            if(sent >= 0)
            {
                return static_cast<uint32_t>(sent) == datagram.GetLength() ? ReturnCode::Success : ReturnCode::InvalidLength;
            }

            if(errno != ENOBUFS && errno != EAGAIN)
            {
                return GetLastError();
            }

            if(Clock::GetUptime() - start >= timeout)
            {
                return ReturnCode::Timeout;
            }

            Clock::Sleep(BufferRetryInterval);
        }
    }

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING) && defined(CONFIG_NET_PKT_TIMESTAMP_THREAD)
    // `timestamp` is when the packet left, by the clock Receive's is by. It's empty if the driver doesn't say within
    // `timeout`. One of these runs at a time on all sockets, and nothing else may send on this one meanwhile.
    //
    // On an interface whose PTP clock Zephyr can't read, a time that came too late for one packet can be given to the next.
    ReturnCode Send(Span<const uint8_t> datagram, IPEndPoint remoteEndPoint, Nullable<int64_t>& timestamp,
        TimeSpan timeout) const
    {
        timestamp.Clear();

        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        Lock turn(_departure.Turn);

        // One may be left from a packet that was stamped after its Send gave up.
        (void) _departure.Stamped.Wait(TimeSpan::Zero());

        auto start = Clock::GetUptime();
        _departure.Earliest = GetPtpTime(remoteEndPoint.Address);
        _departure.Context = zsock_get_context_object(GetDescriptor());
        net_if_register_timestamp_cb(&_departure.Callback, nullptr, nullptr, OnDeparture);

        // Only this packet asks, as each that does costs the driver and Zephyr's timestamp thread work.
        SetTimestamping(SOF_TIMESTAMPING_RX_HARDWARE | SOF_TIMESTAMPING_TX_HARDWARE);
        auto rc = Send(datagram, remoteEndPoint, timeout);
        SetTimestamping(SOF_TIMESTAMPING_RX_HARDWARE);

        auto left = std::max(timeout - (Clock::GetUptime() - start), TimeSpan::Zero());
        auto stamped = rc == ReturnCode::Success && _departure.Stamped.Wait(left) == ReturnCode::Success;

        // No callback is running once this returns, so the time is safe to read.
        net_if_unregister_timestamp_cb(&_departure.Callback);

        if(stamped)
        {
            timestamp = _departure.Time;
        }

        return rc;
    }
#endif

    // InvalidLength if the datagram was longer than the buffer, which then holds its start.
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
    // `timestamp` is when the packet arrived, in nanoseconds by the interface's PTP clock rather than Clock's uptime.
    // It's empty where the driver stamped none.
    ReturnCode Receive(Span<uint8_t> buffer, uint32_t& received, IPEndPoint& remoteEndPoint,
        Nullable<int64_t>& timestamp, TimeSpan timeout) const
    {
        received = 0;
        timestamp.Clear();

        auto rc = Wait(ZSOCK_POLLIN, timeout);
        CHECK_RETURN_CODE(rc);

        struct sockaddr_in address = {};

        // This has to start as zeros: the stack writes the time where it finds a header of no length.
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
    // As long as Zephyr would wait.
    static constexpr TimeSpan DefaultSendTimeout = TimeSpan::FromMilliseconds(CONFIG_NET_SOCKET_MAX_SEND_WAIT);

    uint16_t _port;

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

        // Zephyr 4.3 gives this for a group the interface is in already.
        if(option == IP_ADD_MEMBERSHIP && errno == EALREADY)
        {
            return ReturnCode::Success;
        }

        auto rc = GetLastError();
        auto native = interface.GetInterface();

        // Before Zephyr 4.5 this is an error with no link, though the stack keeps the group and joins it once there is one.
        if(option == IP_ADD_MEMBERSHIP && !interface.IsUp()
            && net_if_ipv4_maddr_lookup(&membership.imr_multiaddr, &native) != nullptr)
        {
            return ReturnCode::Success;
        }

        return rc;
    }
#endif

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING)
    using TimestampMessage = Array<uint8_t, CMSG_SPACE(sizeof(struct net_ptp_time))>;

    static Nullable<int64_t> ReadTimestamp(const struct msghdr& message, const TimestampMessage& control)
    {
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

        return ToNanoseconds(time);
    }

    static Nullable<int64_t> ToNanoseconds(struct net_ptp_time time)
    {
        // A driver that didn't stamp the packet leaves the time at zero, or sets every bit of the seconds.
        if((time.second == 0 && time.nanosecond == 0) || time.second >= NET_TIME_SEC_MAX)
        {
            return {};
        }

        return net_ptp_time_to_ns(&time);
    }

    // A socket that refuses gives no timestamps, and is no worse for it.
    void SetTimestamping(uint8_t flags) const
    {
        (void) zsock_setsockopt(GetDescriptor(), SOL_SOCKET, SO_TIMESTAMPING, &flags, sizeof(flags));
    }
#endif

#if defined(CONFIG_NET_CONTEXT_TIMESTAMPING) && defined(CONFIG_NET_PKT_TIMESTAMP_THREAD)
    // Zephyr hands the time a packet left to a callback that gets the packet and nothing else, so what the one Send
    // that waits for it needs is here.
    struct Departure
    {
        Mutex Turn;
        Semaphore Stamped;
        struct net_if_timestamp_cb Callback;
        const void* Context;
        Nullable<int64_t> Earliest;
        Nullable<int64_t> Time;
    };

    static inline Departure _departure;

    static void OnDeparture(struct net_pkt* packet)
    {
        // Zephyr's own packets, such as PTP's, come here too, and have no socket.
        if(_departure.Context == nullptr || net_pkt_context(packet) != _departure.Context)
        {
            return;
        }

        auto time = ToNanoseconds(*net_pkt_timestamp(packet));

        // From before this packet was sent, it's that of one whose Send gave up.
        if(time.HasValue() && time.GetValue() < _departure.Earliest.GetValueOrDefault())
        {
            return;
        }

        _departure.Time = time;
        _departure.Context = nullptr;
        _departure.Stamped.Release();
    }

    // By the clock of the interface that a packet for `destination` leaves by. Empty if Zephyr knows of none.
    static Nullable<int64_t> GetPtpTime(IPAddress destination)
    {
#if defined(CONFIG_PTP_CLOCK) && defined(CONFIG_NET_L2_ETHERNET)
        auto address = NetworkHelper::ToNative(destination);
        auto clock = net_eth_get_ptp_clock(net_if_ipv4_select_src_iface(&address));
        struct net_ptp_time time = {};

        if(clock != nullptr && ptp_clock_get(clock, &time) == 0)
        {
            return ToNanoseconds(time);
        }
#endif

        return {};
    }
#endif
};

}
