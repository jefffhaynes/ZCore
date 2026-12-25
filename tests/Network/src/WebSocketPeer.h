#pragma once

#include "Array.h"
#include "CoreString.h"
#include "SpanWriter.h"
#include "TcpListener.h"
#include "WebSocketFrame.h"

// The server's end of a WebSocket, as far as the tests need one.
class WebSocketPeer
{
public:
    // Takes a connection and answers its handshake.
    ReturnCode Accept(TcpListener& listener)
    {
        auto rc = listener.Accept(_tcp, Patience);
        CHECK_RETURN_CODE(rc);

        rc = _tcp.SetNoDelay(true);
        CHECK_RETURN_CODE(rc);

        Array<char, WebSocketFrame::KeyLength> key;
        rc = ReadKey(key);
        CHECK_RETURN_CODE(rc);

        auto accept = WebSocketFrame::GetAccept(key);

        for(auto part : { String("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"),
                String("Sec-WebSocket-Accept: "), String(accept.AsSpan()), String("\r\n\r\n") })
        {
            rc = _tcp.Write(part.AsConstBytes());
            CHECK_RETURN_CODE(rc);
        }

        return ReturnCode::Success;
    }

    // Bytes as they are, for frames good and bad.
    ReturnCode Send(Span<const uint8_t> frame)
    {
        return _tcp.Write(frame);
    }

    // The client's next frame, unmasked. InvalidLength if `payload` can't hold it.
    ReturnCode Receive(WebSocketFrame::Header& header, Span<uint8_t> payload)
    {
        Array<uint8_t, WebSocketFrame::MaxHeaderLength> bytes;
        uint32_t extensionLength = 0;

        auto rc = _tcp.Read(bytes.Take(WebSocketFrame::StartLength), Patience);
        CHECK_RETURN_CODE(rc);

        rc = WebSocketFrame::GetExtensionLength(bytes, extensionLength);
        CHECK_RETURN_CODE(rc);

        auto headerLength = WebSocketFrame::StartLength + extensionLength;

        rc = _tcp.Read(bytes.Take(headerLength).Skip(WebSocketFrame::StartLength), Patience);
        CHECK_RETURN_CODE(rc);

        rc = WebSocketFrame::ReadHeader(bytes.Take(headerLength), header);
        CHECK_RETURN_CODE(rc);

        if(!header.IsMasked)
        {
            return ReturnCode::InvalidData;
        }

        if(header.Length > payload.GetLength())
        {
            return ReturnCode::InvalidLength;
        }

        Array<uint8_t, WebSocketFrame::MaskLength> mask;
        rc = bytes.Take(headerLength).Skip(headerLength - WebSocketFrame::MaskLength).CopyTo(mask);
        CHECK_RETURN_CODE(rc);

        payload = payload.Take(static_cast<uint32_t>(header.Length));
        rc = _tcp.Read(payload, Patience);
        CHECK_RETURN_CODE(rc);

        return WebSocketFrame::ApplyMask(payload, payload, mask, 0);
    }

private:
    static constexpr TimeSpan Patience = TimeSpan::FromSeconds(2);
    static constexpr uint32_t MaxRequestLength = 1024;

    TcpClient _tcp;

    // Reads the client's request to its end, and takes the key out of it.
    ReturnCode ReadKey(Span<char> key)
    {
        constexpr String End("\r\n\r\n");
        constexpr String Name("Sec-WebSocket-Key: ");

        Array<char, MaxRequestLength> request;
        SpanWriter<char> writer(request);
        String rest;

        do
        {
            Array<uint8_t, 1> byte;

            auto rc = _tcp.Read(byte, Patience);
            CHECK_RETURN_CODE(rc);

            rc = writer.Write(static_cast<char>(byte.Get<0>()));
            CHECK_RETURN_CODE(rc);

            rest = String(writer.GetWrittenSpan());
        }
        while(rest.GetLength() < End.GetLength() || !(rest.Substring(rest.GetLength() - End.GetLength()) == End));

        for(; !rest.IsEmpty(); rest = rest.Substring(1))
        {
            if(rest.StartsWith(Name))
            {
                return rest.Skip(Name.GetLength()).Take(key.GetLength()).CopyTo(key);
            }
        }

        return ReturnCode::NotFound;
    }
};
