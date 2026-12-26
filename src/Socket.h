#pragma once

#include <concepts>
#include <errno.h>
#include <limits.h>
#include <zephyr/net/socket.h>
#include "Array.h"
#include "NetworkHelper.h"
#include "ErrorConverter.h"
#include "ReturnCode.h"
#include "Span.h"
#include "TimeSpan.h"

#if !defined(CONFIG_NET_SOCKETS) || !defined(CONFIG_NET_IPV4)
#error "Socket needs CONFIG_NET_SOCKETS and CONFIG_NET_IPV4"
#endif

class Socket
{
public:
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    ~Socket()
    {
        (void) Close();
    }

    // It stays open when its peer closes, or its connection fails.
    constexpr bool IsOpen() const
    {
        return _descriptor >= 0;
    }

    ReturnCode Close()
    {
        if(!IsOpen())
        {
            return ReturnCode::Success;
        }

        auto err = zsock_close(_descriptor);
        _descriptor = Closed;

        return err < 0 ? GetLastError() : ReturnCode::Success;
    }

    ReturnCode GetLocalEndPoint(IPEndPoint& endPoint) const
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        struct sockaddr_in address = {};
        socklen_t length = sizeof(address);

        if(zsock_getsockname(_descriptor, reinterpret_cast<struct sockaddr*>(&address), &length) < 0)
        {
            return GetLastError();
        }

        endPoint = NetworkHelper::FromNative(address);

        return ReturnCode::Success;
    }

    // `ready` gets a bit for each socket with something to receive, bit 0 for the first.
    template<std::derived_from<Socket>... TSockets>
    static ReturnCode WaitForAny(uint32_t& ready, TimeSpan timeout, const TSockets&... sockets)
    {
        static_assert(sizeof...(sockets) >= 1 && sizeof...(sockets) <= MostWaitedFor,
            "poll waits for CONFIG_ZVFS_POLL_MAX sockets at most");

        ready = 0;

        if(!(sockets.IsOpen() && ...))
        {
            return ReturnCode::InvalidState;
        }

        Array<struct zsock_pollfd, sizeof...(sockets)> descriptors{ sockets.ToPollDescriptor(ZSOCK_POLLIN)... };

        auto count = zsock_poll(descriptors.GetData(), descriptors.GetLength(), ToPollTimeout(timeout));

        if(count < 0)
        {
            return GetLastError();
        }

        uint32_t bit = 1;

        for(auto& descriptor : descriptors)
        {
            if(descriptor.revents != 0)
            {
                ready |= bit;
            }

            bit <<= 1;
        }

        return count == 0 ? ReturnCode::Timeout : ReturnCode::Success;
    }

protected:
    constexpr Socket()
    {
    }

    constexpr int GetDescriptor() const
    {
        return _descriptor;
    }

    ReturnCode Open(int type, int protocol)
    {
        if(IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        _descriptor = zsock_socket(AF_INET, type, protocol);

        return IsOpen() ? ReturnCode::Success : GetLastError();
    }

    void Attach(int descriptor)
    {
        (void) Close();
        _descriptor = descriptor;
    }

    ReturnCode Bind(IPEndPoint localEndPoint) const
    {
        auto address = NetworkHelper::ToNative(localEndPoint);
        auto err = zsock_bind(_descriptor, reinterpret_cast<struct sockaddr*>(&address), sizeof(address));

        return err < 0 ? GetLastError() : ReturnCode::Success;
    }

    // `events` is ZSOCK_POLLIN or ZSOCK_POLLOUT.
    ReturnCode Wait(short events, TimeSpan timeout) const
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        auto descriptor = ToPollDescriptor(events);
        auto ready = zsock_poll(&descriptor, 1, ToPollTimeout(timeout));

        if(ready < 0)
        {
            return GetLastError();
        }

        return ready == 0 ? ReturnCode::Timeout : ReturnCode::Success;
    }

    static ReturnCode GetLastError()
    {
        return ErrorConverter::Convert(-errno);
    }

private:
    static constexpr int Closed = -1;

    // WaitForAny's `ready` has 32 bits.
#if defined(CONFIG_ZVFS_POLL_MAX)
    static constexpr uint32_t MostWaitedFor = CONFIG_ZVFS_POLL_MAX < 32 ? CONFIG_ZVFS_POLL_MAX : 32;
#else
    static constexpr uint32_t MostWaitedFor = 32;
#endif

    int _descriptor = Closed;

    constexpr struct zsock_pollfd ToPollDescriptor(short events) const
    {
        struct zsock_pollfd descriptor = {};
        descriptor.fd = _descriptor;
        descriptor.events = events;

        return descriptor;
    }

    // Rounded up, so a wait shorter than poll's millisecond still waits.
    static constexpr int ToPollTimeout(TimeSpan timeout)
    {
        if(timeout == TimeSpan::PositiveInfinity())
        {
            return SYS_FOREVER_MS;
        }

        auto milliseconds = timeout.ToMilliseconds();

        if(milliseconds <= 0)
        {
            return 0;
        }

        if(milliseconds >= INT_MAX)
        {
            return INT_MAX;
        }

        auto whole = static_cast<int>(milliseconds);

        return whole < milliseconds ? whole + 1 : whole;
    }
};
