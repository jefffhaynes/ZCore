#pragma once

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
    // A write fails with Timeout once nothing more could be sent for writeTimeout, whether the peer isn't
    // reading or the stack has no buffers free. The latter lasts for good if one connection's data can fill
    // them all, so CONFIG_NET_TCP_MAX_SEND_WINDOW_SIZE is best left at its default, a third of them.
    constexpr explicit TcpClient(TimeSpan writeTimeout = TimeSpan::FromSeconds(10)) : _writeTimeout(writeTimeout)
    {
    }

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    // Over TLS 1.2 where `tls` names credentials: Connect then fails unless the server proves itself
    // against them.
    constexpr explicit TcpClient(TlsOptions tls, TimeSpan writeTimeout = TimeSpan::FromSeconds(10))
        : _writeTimeout(writeTimeout), _tls(tls)
    {
    }
#endif

    // Gives up after the stack's CONFIG_NET_SOCKETS_CONNECT_TIMEOUT. Over TLS it also makes the
    // handshake, which has as long again, or CONFIG_NET_SOCKETS_TLS_CONNECT_TIMEOUT from Zephyr 4.4.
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
        struct sockaddr_in address = {};
        socklen_t length = sizeof(address);

        if(zsock_getpeername(GetDescriptor(), reinterpret_cast<struct sockaddr*>(&address), &length) < 0)
        {
            return GetLastError();
        }

        endPoint = NetworkHelper::FromNative(address);

        return ReturnCode::Success;
    }

    // With delay, the stack holds a short write back until everything before it is acknowledged, which a
    // peer may put off for tens of milliseconds.
    ReturnCode SetNoDelay(bool noDelay)
    {
        int value = noDelay ? 1 : 0;
        auto err = zsock_setsockopt(GetDescriptor(), IPPROTO_TCP, TCP_NODELAY, &value, sizeof(value));

        // This option's failure comes back as the error itself, not through errno.
        return err == -1 ? GetLastError() : ErrorConverter::Convert(err);
    }

    // Timeout if nothing arrives in time. The peer closing counts as arriving, and so does the connection
    // failing: Read then says which it was.
    ReturnCode WaitForData(TimeSpan timeout) const
    {
        return Wait(ZSOCK_POLLIN, timeout);
    }

    // What has arrived, without waiting. A connection that has failed, or that the stack has given up on, is
    // Disconnected. One the peer has closed reads nothing, and is at the end of its stream.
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

    // As InputStream's, but it sleeps in poll until data arrives rather than retrying, and gives Disconnected
    // where the peer closes before it has sent enough.
    ReturnCode Read(Span<uint8_t> data, TimeSpan timeout = TimeSpan::FromSeconds(1))
    {
        auto start = Clock::GetUptime();

        while(!data.IsEmpty())
        {
            uint32_t read = 0;
            auto rc = Read(data, read);
            CHECK_RETURN_CODE(rc);

            data = data.Skip(read);

            if(data.IsEmpty())
            {
                break;
            }

            if(_isEndOfStream)
            {
                return ReturnCode::Disconnected;
            }

            rc = WaitForData(timeout - (Clock::GetUptime() - start));
            CHECK_RETURN_CODE(rc);
        }

        return ReturnCode::Success;
    }

    // True once the peer has closed and everything it sent has been read.
    bool IsEndOfStream() override
    {
        return _isEndOfStream;
    }

    // Disconnected if the connection has failed. See the constructor for Timeout.
    ReturnCode Write(Span<const uint8_t> data) override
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

            // EAGAIN is the peer not reading, and ENOBUFS the stack out of buffers. Over TLS the stack ends
            // the connection when it's out of buffers, which isn't ENOBUFS.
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

            auto left = _writeTimeout - (now - stalledAt);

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

private:
    friend class TcpListener;

    static constexpr TimeSpan BufferRetryInterval = TimeSpan::FromMilliseconds(10);

    TimeSpan _writeTimeout;
    bool _isEndOfStream = false;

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

    // What a read or write failed with, on a connection that was made.
    static ReturnCode GetConnectionError()
    {
        switch(errno)
        {
            // The stack giving up on a peer that no longer answers. Timeout would invite another try.
            case ETIMEDOUT:
            // TLS ending the connection, over what the peer sent or for want of memory.
            case ECONNABORTED:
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
