#pragma once

#include "TcpClient.h"

namespace ZCore
{

class TcpListener : public Socket
{
public:
    constexpr explicit TcpListener(uint16_t port, uint32_t backlog = 1) : _port(port), _backlog(backlog)
    {
    }

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    constexpr TcpListener(uint16_t port, TlsOptions tls, uint32_t backlog = 1) : _port(port), _backlog(backlog), _tls(tls)
    {
    }
#endif

    ReturnCode Start()
    {
        if(IsOpen())
        {
            return ReturnCode::Success;
        }

        auto rc = Open(SOCK_STREAM, GetProtocol());
        CHECK_RETURN_CODE(rc);

        rc = Listen();

        if(rc != ReturnCode::Success)
        {
            (void) Close();
        }

        return rc;
    }

    // After an error the listener is still good for the next client if it IsOpen, and needs Start if not.
    //
    // Before Zephyr 4.5.1 this makes the TLS handshake too, on top of `timeout`, and a silent client holds up everyone
    // else until the stack's own handshake timeout. Keep that short on a server.
    ReturnCode Accept(TcpClient& client, TimeSpan timeout)
    {
        auto start = Clock::GetUptime();

        do
        {
            short ready = 0;
            auto rc = Wait(ZSOCK_POLLIN, timeout - (Clock::GetUptime() - start), ready);
            CHECK_RETURN_CODE(rc);

            if((ready & ~ZSOCK_POLLIN) != 0)
            {
                rc = Recover();
                CHECK_RETURN_CODE(rc);
                continue;
            }

            auto descriptor = zsock_accept(GetDescriptor(), nullptr, nullptr);

            if(descriptor >= 0)
            {
                client.Attach(descriptor);
                return ReturnCode::Success;
            }

            // A client that has gone already, or whose handshake failed, is no reason to stop waiting for the next.
            if(errno != ECONNABORTED && errno != EAGAIN && errno != ETIMEDOUT)
            {
                return GetLastError();
            }
        }
        while(Clock::GetUptime() - start < timeout);

        return ReturnCode::Timeout;
    }

private:
    uint16_t _port;
    uint32_t _backlog;

    ReturnCode Listen()
    {
        auto rc = Secure();
        CHECK_RETURN_CODE(rc);

        // Or a client that goes between poll and accept would leave Accept waiting for another without its timeout.
        if(zsock_fcntl(GetDescriptor(), ZVFS_F_SETFL, ZVFS_O_NONBLOCK) < 0)
        {
            return GetLastError();
        }

        // Lets it restart while connections it accepted are still open or closing.
        int reuse = 1;
        zsock_setsockopt(GetDescriptor(), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

        rc = Bind(IPEndPoint(IPAddress::Any(), _port));
        CHECK_RETURN_CODE(rc);

        return zsock_listen(GetDescriptor(), static_cast<int>(_backlog)) < 0 ? GetLastError() : ReturnCode::Success;
    }

    // Before Zephyr 4.4 a pulled cable ends every listener. Before 4.3.2 the next pull crashes if one is still open.
    ReturnCode Recover()
    {
        int error = 0;
        socklen_t length = sizeof(error);

        if(zsock_getsockopt(GetDescriptor(), SOL_SOCKET, SO_ERROR, &error, &length) < 0 || error != ENETDOWN)
        {
            // Another thread has closed it.
            return ReturnCode::InvalidState;
        }

        (void) Close();

        // The port is free once the stack's own thread has run.
        Clock::Sleep(TimeSpan::FromMilliseconds(1));

        return Start();
    }

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    TlsOptions _tls;

    constexpr int GetProtocol() const
    {
        return _tls.IsEnabled() ? static_cast<int>(IPPROTO_TLS_1_2) : static_cast<int>(IPPROTO_TCP);
    }

    ReturnCode Secure() const
    {
        if(!_tls.IsEnabled())
        {
            return ReturnCode::Success;
        }

#if defined(ZSOCK_TLS_HANDSHAKE_ON_ACCEPT)
        // Leaves the handshake to the connection. A stack that can't makes it in Accept, so failing here is no error.
        int isOnAccept = 0;
        zsock_setsockopt(GetDescriptor(), SOL_TLS, ZSOCK_TLS_HANDSHAKE_ON_ACCEPT, &isOnAccept, sizeof(isOnAccept));
#endif

        return _tls.Apply(GetDescriptor());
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
};

}
