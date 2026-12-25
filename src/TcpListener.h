#pragma once

#include "TcpClient.h"

class TcpListener : public Socket
{
public:
    // backlog is how many connections can wait to be accepted.
    constexpr explicit TcpListener(uint16_t port, uint32_t backlog = 1) : _port(port), _backlog(backlog)
    {
    }

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    // Over TLS 1.2, where `tls` names the certificate and key the server presents.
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

        // Lets it restart on its port while connections it accepted are still open or closing.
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

    // Timeout if nobody connects in time. Closes whatever the client had open.
    //
    // Over TLS there's a handshake too, which a client can draw out by saying nothing:
    // - From Zephyr 4.5.1 the connection makes it as it's first read, written or waited on, so it holds up
    //   nobody else. Until it's made the connection is only quiet. Its reads and writes fail once the
    //   handshake has, or has taken longer than the stack's CONFIG_NET_SOCKETS_TLS_CONNECT_TIMEOUT.
    // - Before that Accept makes it, on top of `timeout`, and nobody else is accepted meanwhile. Accept
    //   fails if the handshake does, and with Timeout once it has taken the stack's
    //   CONFIG_NET_SOCKETS_CONNECT_TIMEOUT, or from Zephyr 4.4 CONFIG_NET_SOCKETS_TLS_CONNECT_TIMEOUT. Keep
    //   that short on a server.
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
        // Leaves the handshake to the connection. A stack that can't, such as a modem's own, makes it in
        // Accept as before, so failing here is no error.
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
