#pragma once

#include "TcpClient.h"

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
        auto rc = Open(SOCK_STREAM, GetProtocol());
        CHECK_RETURN_CODE(rc);

        rc = Secure();

        if(rc != ReturnCode::Success)
        {
            (void) Close();
            return rc;
        }

        // Lets it restart while connections it accepted are still open or closing.
        int reuse = 1;
        zsock_setsockopt(GetDescriptor(), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

        rc = Bind(IPEndPoint(IPAddress::Any(), _port));

        if(rc == ReturnCode::Success && zsock_listen(GetDescriptor(), static_cast<int>(_backlog)) < 0)
        {
            rc = GetLastError();
        }

        if(rc != ReturnCode::Success)
        {
            (void) Close();
        }

        return rc;
    }

    // Before Zephyr 4.5.1 this makes the TLS handshake too, on top of `timeout`, and a silent client holds up everyone
    // else until the stack's own handshake timeout. Keep that short on a server.
    ReturnCode Accept(TcpClient& client, TimeSpan timeout) const
    {
        auto rc = Wait(ZSOCK_POLLIN, timeout);
        CHECK_RETURN_CODE(rc);

        auto descriptor = zsock_accept(GetDescriptor(), nullptr, nullptr);

        if(descriptor < 0)
        {
            return errno == EAGAIN ? ReturnCode::Timeout : GetLastError();
        }

        client.Attach(descriptor);

        return ReturnCode::Success;
    }

private:
    uint16_t _port;
    uint32_t _backlog;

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
