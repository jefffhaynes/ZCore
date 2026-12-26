#pragma once

#include <zephyr/random/random.h>
#include "Array.h"
#include "Clock.h"
#include "CoreString.h"
#include "Lock.h"
#include "Mutex.h"
#include "StringParser.h"
#include "TcpClient.h"
#include "WebSocketFrame.h"

#if !defined(CONFIG_CSPRNG_ENABLED) && !defined(CONFIG_TEST_CSPRNG_GENERATOR)
#error "WebSocketClient needs a secure random generator: CONFIG_ENTROPY_GENERATOR, and a driver for it"
#endif

namespace ZCore
{

// Zephyr's own WebSocket client copies every message into heap memory to mask it, and needs mbedTLS for SHA-1.
//
// One thread may send while another receives. Call Connect and Close with neither under way.
class WebSocketClient
{
public:
    static constexpr uint16_t SwitchingProtocols = 101;

    // With the path, the host and every header. What the protocol itself needs is about 140 bytes.
    static constexpr uint32_t MaxRequestLength = 512;

    // `timeout` bounds the handshake, and each frame once it has started.
    explicit WebSocketClient(TimeSpan timeout = TimeSpan::FromSeconds(10)) : _timeout(timeout)
    {
    }

#if defined(CONFIG_NET_SOCKETS_SOCKOPT_TLS)
    explicit WebSocketClient(TlsOptions tls, TimeSpan timeout = TimeSpan::FromSeconds(10))
        : _tcp(tls), _timeout(timeout),
          _segmentLength(tls.IsEnabled() ? SegmentLength - TlsRecordOverhead : SegmentLength)
    {
    }
#endif

    bool IsOpen() const
    {
        return _tcp.IsOpen() && !_isBroken;
    }

    // 0 if the server didn't answer the last Connect.
    uint16_t GetStatus() const
    {
        return _status;
    }

    // `headers` are further request lines, each ending in CRLF.
    ReturnCode Connect(IPEndPoint endPoint, String host, String path, String headers = String())
    {
        (void) Close();
        _status = 0;

        auto rc = _tcp.Connect(endPoint);
        CHECK_RETURN_CODE(rc);

        rc = Upgrade(host, path, headers);

        if(rc != ReturnCode::Success)
        {
            (void) _tcp.Close();
        }

        return rc;
    }

    ReturnCode Close()
    {
        if(IsOpen())
        {
            // The server may already be gone, and the connection closes either way.
            (void) Send(Span<const uint8_t>(), WebSocketOpcode::Close);
        }

        _isBroken = false;

        return _tcp.Close();
    }

    ReturnCode Send(Span<const uint8_t> message, WebSocketOpcode opcode = WebSocketOpcode::Binary)
    {
        return Send(message, Span<const uint8_t>(), opcode);
    }

    ReturnCode Send(Span<const uint8_t> head, Span<const uint8_t> body, WebSocketOpcode opcode = WebSocketOpcode::Binary)
    {
        Lock lock(_sendMutex);

        if(!IsOpen())
        {
            return ReturnCode::InvalidState;
        }

        auto rc = SendFrame(head, body, opcode);

        // Part of a frame may have gone, and nothing sent after that would make sense to the server.
        return rc == ReturnCode::Success ? rc : Break(rc);
    }

    // Pings are answered and pongs skipped on the way, but a Close comes back as a message: a status of two bytes, high
    // byte first, and a reason in text, cut to fit. InvalidLength if `buffer` can't hold any other message, which is then
    // skipped. Timeout if none has started.
    ReturnCode Receive(Span<uint8_t> buffer, uint32_t& length, WebSocketOpcode& opcode, TimeSpan timeout)
    {
        length = 0;

        auto start = Clock::GetUptime();

        while(true)
        {
            if(!IsOpen())
            {
                return ReturnCode::InvalidState;
            }

            auto rc = _tcp.WaitForData(timeout - (Clock::GetUptime() - start));
            CHECK_RETURN_CODE(rc);

            auto deadline = Clock::GetUptime() + _timeout;

            WebSocketFrame::Header header;
            rc = ReadHeader(header, deadline);

            if(rc != ReturnCode::Success)
            {
                return BreakOff(rc);
            }

            opcode = header.Opcode;

            if(WebSocketFrame::IsControl(opcode))
            {
                Array<uint8_t, WebSocketFrame::MaxControlLength> control;
                auto payload = control.Take(static_cast<uint32_t>(header.Length));

                rc = _tcp.Read(payload, deadline - Clock::GetUptime());

                if(rc != ReturnCode::Success)
                {
                    return BreakOff(rc);
                }

                if(opcode == WebSocketOpcode::Close)
                {
                    // The server may not wait for this echo, which completes the closing handshake.
                    (void) Send(payload.Take(sizeof(uint16_t)), WebSocketOpcode::Close);
                    _isBroken = true;

                    auto reason = payload.Take(buffer.GetLength());
                    length = reason.GetLength();

                    return reason.CopyTo(buffer);
                }

                if(opcode == WebSocketOpcode::Ping)
                {
                    rc = Send(payload, WebSocketOpcode::Pong);

                    if(rc != ReturnCode::Success)
                    {
                        return BreakOff(rc);
                    }
                }

                continue;
            }

            // A server may split a message across frames, but none we talk to does.
            if(!header.IsFinal || opcode == WebSocketOpcode::Continuation)
            {
                return Break(ReturnCode::NotSupported);
            }

            if(header.Length > buffer.GetLength())
            {
                rc = Skip(header.Length, deadline);

                return rc == ReturnCode::Success ? ReturnCode::InvalidLength : BreakOff(rc);
            }

            length = static_cast<uint32_t>(header.Length);
            rc = _tcp.Read(buffer.Take(length), deadline - Clock::GetUptime());

            return rc == ReturnCode::Success ? rc : BreakOff(rc);
        }
    }

private:
    // An Ethernet segment's worth of TCP payload, so each write leaves as one packet. Over TLS that takes Mbed TLS
    // content buffers of 2048 bytes or more: at their default of 1500, Zephyr splits the record in two.
    static constexpr uint32_t SegmentLength = 1460;

    // AES-GCM's 5-byte header, 8 bytes of nonce and 16-byte tag.
    static constexpr uint32_t TlsRecordOverhead = 29;

    static constexpr uint32_t MaxLineLength = 128;
    static constexpr uint32_t MaxResponseLength = 4096;
    static constexpr uint32_t StatusLength = 3;

    TcpClient _tcp;
    TimeSpan _timeout;
    uint32_t _segmentLength = SegmentLength;
    Mutex _sendMutex;
    Array<uint8_t, SegmentLength> _segment;
    uint16_t _status = 0;
    bool _isBroken = false;

    ReturnCode Break(ReturnCode rc)
    {
        _isBroken = true;
        return rc;
    }

    // For a frame that didn't get to its end. Receive's Timeout would say that none had started.
    ReturnCode BreakOff(ReturnCode rc)
    {
        return Break(rc == ReturnCode::Timeout ? ReturnCode::Disconnected : rc);
    }

    ReturnCode SendFrame(Span<const uint8_t> head, Span<const uint8_t> body, WebSocketOpcode opcode)
    {
        Array<uint8_t, WebSocketFrame::MaskLength> mask;

        auto rc = FillRandom(mask);
        CHECK_RETURN_CODE(rc);

        auto deadline = Clock::GetUptime() + _timeout;
        auto segment = _segment.Take(_segmentLength);
        uint32_t used = 0;
        uint64_t offset = 0;

        rc = WebSocketFrame::WriteHeader(segment, opcode, static_cast<uint64_t>(head.GetLength()) + body.GetLength(), mask,
            used);
        CHECK_RETURN_CODE(rc);

        for(auto part : { head, body })
        {
            while(!part.IsEmpty())
            {
                if(used == segment.GetLength())
                {
                    rc = _tcp.Write(segment, deadline - Clock::GetUptime());
                    CHECK_RETURN_CODE(rc);

                    used = 0;
                }

                auto chunk = part.Take(segment.GetLength() - used);

                rc = WebSocketFrame::ApplyMask(chunk, segment.Skip(used), mask, offset);
                CHECK_RETURN_CODE(rc);

                used += chunk.GetLength();
                offset += chunk.GetLength();
                part = part.Skip(chunk.GetLength());
            }
        }

        return _tcp.Write(segment.Take(used), deadline - Clock::GetUptime());
    }

    // The protocol asks for masks and nonces nobody can predict.
    static ReturnCode FillRandom(Span<uint8_t> data)
    {
        auto err = sys_csrand_get(data.GetData(), data.GetLength());
        return ErrorConverter::Convert(err);
    }

    ReturnCode ReadHeader(WebSocketFrame::Header& header, TimeSpan deadline)
    {
        Array<uint8_t, WebSocketFrame::MaxHeaderLength> bytes;
        uint32_t extensionLength = 0;

        auto rc = _tcp.Read(bytes.Take(WebSocketFrame::StartLength), deadline - Clock::GetUptime());
        CHECK_RETURN_CODE(rc);

        rc = WebSocketFrame::GetExtensionLength(bytes, extensionLength);
        CHECK_RETURN_CODE(rc);

        rc = _tcp.Read(bytes.Skip(WebSocketFrame::StartLength).Take(extensionLength), deadline - Clock::GetUptime());
        CHECK_RETURN_CODE(rc);

        rc = WebSocketFrame::ReadHeader(bytes.Take(WebSocketFrame::StartLength + extensionLength), header);
        CHECK_RETURN_CODE(rc);

        // Only clients mask.
        return header.IsMasked ? ReturnCode::InvalidData : ReturnCode::Success;
    }

    ReturnCode Skip(uint64_t length, TimeSpan deadline)
    {
        Array<uint8_t, MaxLineLength> discarded;

        while(length > 0)
        {
            auto chunk = discarded.Take(length < MaxLineLength ? static_cast<uint32_t>(length) : MaxLineLength);

            auto rc = _tcp.Read(chunk, deadline - Clock::GetUptime());
            CHECK_RETURN_CODE(rc);

            length -= chunk.GetLength();
        }

        return ReturnCode::Success;
    }

    ReturnCode Upgrade(String host, String path, String headers)
    {
        auto deadline = Clock::GetUptime() + _timeout;

        auto rc = _tcp.SetNoDelay(true);
        CHECK_RETURN_CODE(rc);

        Array<uint8_t, WebSocketFrame::NonceLength> nonce;

        rc = FillRandom(nonce);
        CHECK_RETURN_CODE(rc);

        auto key = WebSocketFrame::GetKey(nonce);

        Array<char, MaxRequestLength> request;
        SpanWriter<char> writer(request);

        for(auto part : { String("GET "), path, String(" HTTP/1.1\r\nHost: "), host,
                String("\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: "),
                String(key.AsSpan()), String("\r\n"), headers, String("\r\n") })
        {
            rc = writer.Write(part);
            CHECK_RETURN_CODE(rc);
        }

        rc = _tcp.Write(writer.GetWrittenSpan().AsConstBytes(), deadline - Clock::GetUptime());
        CHECK_RETURN_CODE(rc);

        return ReadResponse(WebSocketFrame::GetAccept(key), deadline);
    }

    ReturnCode ReadResponse(Array<char, WebSocketFrame::AcceptLength> expectedAccept, TimeSpan deadline)
    {
        uint32_t remaining = MaxResponseLength;
        bool isAccepted = false;

        for(bool isStatusLine = true; ; isStatusLine = false)
        {
            Array<char, MaxLineLength> buffer;
            String line;

            auto rc = ReadLine(buffer, line, deadline, remaining);
            CHECK_RETURN_CODE(rc);

            if(isStatusLine)
            {
                // "HTTP/1.1 101 Switching Protocols"
                auto space = line.IndexOf(' ');

                if(space < 0 || !StringParser::TryParse(String(line.Skip(space + 1).Take(StatusLength)), _status))
                {
                    return ReturnCode::InvalidData;
                }
            }
            else if(line.IsEmpty())
            {
                break;
            }
            else
            {
                String value;

                if(TryGetHeader(line, "sec-websocket-accept", value))
                {
                    isAccepted = value == String(expectedAccept.AsSpan());
                }
            }
        }

        if(_status != SwitchingProtocols)
        {
            return ReturnCode::InvalidOperation;
        }

        return isAccepted ? ReturnCode::Success : ReturnCode::InvalidData;
    }

    // A byte at a time, so nothing of the first frame is taken with the response.
    ReturnCode ReadLine(Span<char> buffer, String& line, TimeSpan deadline, uint32_t& remaining)
    {
        SpanWriter<char> writer(buffer);

        while(true)
        {
            if(remaining == 0)
            {
                return ReturnCode::InvalidData;
            }

            Array<uint8_t, 1> byte;

            auto rc = _tcp.Read(byte, deadline - Clock::GetUptime());
            CHECK_RETURN_CODE(rc);

            remaining--;

            if(byte.Get<0>() == '\n')
            {
                break;
            }

            if(byte.Get<0>() != '\r')
            {
                // Fails once the line is too long, which loses its end.
                (void) writer.Write(static_cast<char>(byte.Get<0>()));
            }
        }

        line = String(writer.GetWrittenSpan());

        return ReturnCode::Success;
    }

    // `name` must be in lower case.
    static bool TryGetHeader(String line, String name, String& value)
    {
        auto colon = line.IndexOf(':');

        if(colon < 0 || static_cast<uint32_t>(colon) != name.GetLength())
        {
            return false;
        }

        uint32_t index = 0;

        for(auto actual : line.Take(colon))
        {
            auto lower = actual >= 'A' && actual <= 'Z' ? static_cast<char>(actual - 'A' + 'a') : actual;

            if(!name.TryCompare(index, lower))
            {
                return false;
            }

            index++;
        }

        value = String(line.Skip(colon + 1));

        while(value.TryCompare(0, ' ') || value.TryCompare(0, '\t'))
        {
            value = value.Substring(1);
        }

        while(!value.IsEmpty() && (value.TryCompare(value.GetLength() - 1, ' ') || value.TryCompare(value.GetLength() - 1, '\t')))
        {
            value = String(value.Take(value.GetLength() - 1));
        }

        return true;
    }
};

}
