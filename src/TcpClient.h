#pragma once

#include <algorithm>
#include "Socket.h"
#include "Clock.h"
#include "Streams/InputStream.h"
#include "Streams/OutputStream.h"

#if !defined(CONFIG_NET_TCP)
#error "TcpClient needs CONFIG_NET_TCP"
#endif

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
#include "Tls.h"
#endif

class TcpClient : public Socket, public InputStream, public OutputStream
{
public:
    // `writeTimeout` bounds each pause in a write, not the whole of it.
    //
    // Leave CONFIG_NET_TCP_MAX_SEND_WINDOW_SIZE at its default: with more, one connection's data can fill all of the
    // stack's buffers, and its writes then time out for good.
    constexpr explicit TcpClient(TimeSpan writeTimeout = TimeSpan::FromSeconds(10)) : _writeTimeout(writeTimeout)
    {
    }

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    constexpr explicit TcpClient(TlsOptions tls, TimeSpan writeTimeout = TimeSpan::FromSeconds(10))
        : _writeTimeout(writeTimeout), _tls(tls)
    {
    }
#endif

    // The stack's CONFIG_NET_SOCKETS_CONNECT_TIMEOUT bounds this.
    ReturnCode Connect(IPEndPoint remoteEndPoint)
    {
        auto rc = Open(SOCK_STREAM, GetProtocol());
        CHECK_RETURN_CODE(rc);

        rc = Secure();

        if(rc != ReturnCode::Success)
        {
            (void) Close();
            return rc;
        }

        auto address = NetworkHelper::ToNative(remoteEndPoint);

        if(zsock_connect(GetDescriptor(), reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) < 0)
        {
            rc = GetLastError();
            (void) Close();
            return rc;
        }

        _isEndOfStream = false;

        return ReturnCode::Success;
    }

    ReturnCode GetRemoteEndPoint(IPEndPoint& endPoint) const
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        struct sockaddr_in address = {};
        socklen_t length = sizeof(address);

        if(zsock_getpeername(GetDescriptor(), reinterpret_cast<struct sockaddr*>(&address), &length) < 0)
        {
            return GetLastError();
        }

        endPoint = NetworkHelper::FromNative(address);

        return ReturnCode::Success;
    }

    // With delay, the stack holds a short write back until everything before it is acknowledged.
    ReturnCode SetNoDelay(bool noDelay)
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        int value = noDelay ? 1 : 0;
        auto err = zsock_setsockopt(GetDescriptor(), IPPROTO_TCP, TCP_NODELAY, &value, sizeof(value));

        // This option's failure comes back as the error itself, not through errno.
        return err == -1 ? GetLastError() : ErrorConverter::Convert(err);
    }

#if defined(CONFIG_NET_TCP_KEEPALIVE)
    // Ends the connection once the peer has been quiet for `idle` and then left `probes` questions unanswered, one each
    // `interval`. Without this, one that only reads never notices a peer that vanished. Times are rounded up to seconds.
    ReturnCode SetKeepAlive(TimeSpan idle, TimeSpan interval, uint32_t probes)
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        auto rc = SetOption(IPPROTO_TCP, TCP_KEEPIDLE, RoundUp(idle.ToSeconds()));
        CHECK_RETURN_CODE(rc);

        rc = SetOption(IPPROTO_TCP, TCP_KEEPINTVL, RoundUp(interval.ToSeconds()));
        CHECK_RETURN_CODE(rc);

        rc = SetOption(IPPROTO_TCP, TCP_KEEPCNT, static_cast<int>(probes));
        CHECK_RETURN_CODE(rc);

        return SetOption(SOL_SOCKET, SO_KEEPALIVE, 1);
    }
#endif

    // The peer closing counts as arriving, and so does the connection failing. Read then says which it was.
    ReturnCode WaitForData(TimeSpan timeout) const override
    {
        return Wait(ZSOCK_POLLIN, timeout);
    }

    ReturnCode Read(Span<uint8_t> data, uint32_t& read) override
    {
        read = 0;

        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        if(data.IsEmpty())
        {
            return ReturnCode::Success;
        }

        auto length = zsock_recv(GetDescriptor(), data.GetData(), data.GetLength(), ZSOCK_MSG_DONTWAIT);

        if(length > 0)
        {
            read = static_cast<uint32_t>(length);
        }
        else if(length == 0)
        {
            _isEndOfStream = true;
        }
        else if(errno != EAGAIN)
        {
            return GetConnectionError();
        }

        return ReturnCode::Success;
    }

    using InputStream::Read;

    bool IsEndOfStream() override
    {
        return _isEndOfStream;
    }

    ReturnCode GetEndOfStreamError() override
    {
        return ReturnCode::Disconnected;
    }

    // Over TLS, Zephyr ends the connection when the stack is out of buffers, rather than let this wait for some. Give
    // such an app plenty, with CONFIG_NET_BUF_TX_COUNT and CONFIG_NET_PKT_TX_COUNT.
    ReturnCode Write(Span<const uint8_t> data) override
    {
        return Write(data, _writeTimeout, TimeSpan::PositiveInfinity());
    }

    // `timeout` bounds the whole write.
    ReturnCode Write(Span<const uint8_t> data, TimeSpan timeout)
    {
        return Write(data, timeout, Clock::GetUptime() + timeout);
    }

private:
    friend class TcpListener;

    TimeSpan _writeTimeout;
    bool _isEndOfStream = false;

    ReturnCode Write(Span<const uint8_t> data, TimeSpan longestPause, TimeSpan deadline)
    {
        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        bool isStalled = false;
        auto stalledAt = TimeSpan::Zero();

        while(!data.IsEmpty())
        {
            auto sent = zsock_send(GetDescriptor(), data.GetData(), data.GetLength(), ZSOCK_MSG_DONTWAIT);

            if(sent >= 0)
            {
                data = data.Skip(static_cast<uint32_t>(sent));
                isStalled = false;
                continue;
            }

            // EAGAIN is the peer not reading, and ENOBUFS the stack out of buffers.
            auto isOutOfBuffers = errno == ENOBUFS;

            if(errno != EAGAIN && !isOutOfBuffers)
            {
                return GetConnectionError();
            }

            auto now = Clock::GetUptime();

            if(!isStalled)
            {
                isStalled = true;
                stalledAt = now;
            }

            auto left = std::min(stalledAt + longestPause, deadline) - now;

            if(left <= TimeSpan::Zero())
            {
                return ReturnCode::Timeout;
            }

            if(isOutOfBuffers)
            {
                // Not poll, which only looks at the peer's window, and would call the socket writable.
                Clock::Sleep(BufferRetryInterval);
            }
            else
            {
                auto rc = Wait(ZSOCK_POLLOUT, left);
                CHECK_RETURN_CODE(rc);
            }
        }

        return ReturnCode::Success;
    }

#if defined(CONFIG_NET_TCP_KEEPALIVE)
    ReturnCode SetOption(int level, int option, int value) const
    {
        auto err = zsock_setsockopt(GetDescriptor(), level, option, &value, sizeof(value));
        return err < 0 ? GetLastError() : ReturnCode::Success;
    }
#endif

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    TlsOptions _tls;

    constexpr int GetProtocol() const
    {
        return _tls.IsEnabled() ? static_cast<int>(IPPROTO_TLS_1_2) : static_cast<int>(IPPROTO_TCP);
    }

    ReturnCode Secure() const
    {
        return _tls.IsEnabled() ? _tls.Apply(GetDescriptor()) : ReturnCode::Success;
    }
#else
    static constexpr int GetProtocol()
    {
        return IPPROTO_TCP;
    }

    static constexpr ReturnCode Secure()
    {
        return ReturnCode::Success;
    }
#endif

    static ReturnCode GetConnectionError()
    {
        switch(errno)
        {
            // The stack giving up on a peer that no longer answers. Timeout would invite another try.
            case ETIMEDOUT:
            // TLS ending the connection, over what the peer sent or for want of memory.
            case EIO: return ReturnCode::Disconnected;
            default: return GetLastError();
        }
    }

    void Attach(int descriptor)
    {
        Socket::Attach(descriptor);
        _isEndOfStream = false;
    }
};
