#pragma once

#include <zephyr/net/net_if.h>
#include <zephyr/net/net_pkt.h>
#include "Array.h"
#include "IPAddress.h"
#include "MemoryMarshal.h"
#include "Nullable.h"
#include "SpanReader.h"
#include "SpanWriter.h"

using namespace ZCore;

// Gives the interface whose packets it gets an address, as the router on its network would.
class DhcpServer
{
public:
    static constexpr IPAddress Address{198, 51, 100, 254};
    static constexpr IPAddress Lease{198, 51, 100, 7};
    static constexpr IPAddress Mask{255, 255, 255, 0};
    static constexpr IPAddress Everyone = IPAddress::Broadcast();

    static inline bool IsOn = false;
    static inline Nullable<IPAddress> TimeServer;

    static void Receive(struct net_pkt* packet)
    {
        Request request;

        if(IsOn && Read(packet, request))
        {
            Answer(net_pkt_iface(packet), request);
        }
    }

private:
    static constexpr uint32_t EthernetLength = 14;
    static constexpr uint32_t IPLength = 20;
    static constexpr uint32_t UdpLength = 8;

    static constexpr uint16_t EthernetIP = 0x0800;
    static constexpr uint8_t Udp = 17;
    static constexpr uint16_t ServerPort = 67;
    static constexpr uint16_t ClientPort = 68;
    static constexpr uint32_t LeaseSeconds = 3600;

    // Where a DHCP message has the client's new address, and where its options start.
    static constexpr uint32_t NewAddressOffset = 16;
    static constexpr uint32_t HeaderLength = 240;

    enum class Option : uint8_t
    {
        SubnetMask = 1,
        TimeServers = 42,
        LeaseTime = 51,
        MessageType = 53,
        ServerIdentifier = 54,
        ParameterRequest = 55,
        End = 255
    };

    enum class Message : uint8_t
    {
        Discover = 1,
        Offer = 2,
        Request = 3,
        Acknowledge = 5
    };

    struct Request
    {
        Array<uint8_t, HeaderLength> Header;
        Message Type = {};
        bool WantsTimeServer = false;
    };

    static bool Read(struct net_pkt* packet, Request& request)
    {
        Array<uint8_t, 600> buffer;
        auto frame = buffer.Take(net_pkt_get_len(packet));

        net_pkt_cursor_init(packet);

        if(net_pkt_read(packet, frame.GetData(), frame.GetLength()) < 0)
        {
            return false;
        }

        uint16_t port = 0;
        (void) BinaryPrimitives::ReadBigEndian(frame.Skip(EthernetLength + IPLength + 2), port);

        auto message = frame.Skip(EthernetLength + IPLength + UdpLength);

        if(port != ServerPort || message.Take(HeaderLength).CopyTo(request.Header) != ReturnCode::Success)
        {
            return false;
        }

        SpanReader<uint8_t> reader(message.Skip(HeaderLength));
        Option option = {};
        uint8_t length = 0;

        while(reader.Read(option) == ReturnCode::Success && option != Option::End
            && reader.Read(length) == ReturnCode::Success)
        {
            auto value = reader.ReadSpan(length);

            if(option == Option::MessageType)
            {
                uint8_t type = 0;
                (void) value.TryGet(0, type);
                request.Type = static_cast<Message>(type);
            }
            else if(option == Option::ParameterRequest)
            {
                request.WantsTimeServer = std::ranges::find(value, static_cast<uint8_t>(Option::TimeServers)) != value.end();
            }
        }

        return true;
    }

    static void Answer(struct net_if* interface, Request& request)
    {
        constexpr uint8_t Reply = 2;

        (void) request.Header.TrySet(0, Reply);
        (void) ToSpan(Lease).CopyTo(request.Header.Skip(NewAddressOffset));

        Array<uint8_t, 600> buffer;
        SpanWriter<uint8_t> message(buffer.Skip(EthernetLength + IPLength + UdpLength), Endianness::BigEndian);

        (void) message.Write(request.Header.AsSpan());
        (void) message.Write(Option::MessageType, uint8_t{1},
            request.Type == Message::Discover ? Message::Offer : Message::Acknowledge);
        Write(message, Option::ServerIdentifier, Address);
        Write(message, Option::SubnetMask, Mask);
        (void) message.Write(Option::LeaseTime, uint8_t{sizeof(LeaseSeconds)}, LeaseSeconds);

        if(TimeServer.HasValue() && request.WantsTimeServer)
        {
            Write(message, Option::TimeServers, TimeServer.GetValue());
        }

        (void) message.Write(Option::End);

        auto datagramLength = static_cast<uint16_t>(UdpLength + message.GetWritten());

        SpanWriter<uint8_t> header(buffer, Endianness::BigEndian);
        const Array<uint8_t, 6> everyone = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
        const Array<uint8_t, 6> router = { 0x00, 0x00, 0x5E, 0x00, 0x53, 0x02 };

        (void) header.Write(everyone.AsSpan());
        (void) header.Write(router.AsSpan());
        (void) header.Write(EthernetIP);

        WriteIPHeader(header, datagramLength);

        // No checksum, which UDP allows.
        (void) header.Write(ServerPort, ClientPort, datagramLength, uint16_t{0});

        auto frame = buffer.Take(header.GetWritten() + message.GetWritten());
        auto* packet = net_pkt_rx_alloc_with_buffer(interface, frame.GetLength(), AF_UNSPEC, IPPROTO_IP, K_NO_WAIT);

        if(packet != nullptr && (net_pkt_write(packet, frame.GetData(), frame.GetLength()) < 0
            || net_recv_data(interface, packet) < 0))
        {
            net_pkt_unref(packet);
        }
    }

    static Span<const uint8_t> ToSpan(const IPAddress& address)
    {
        return MemoryMarshal::AsConstBytesUnsafe(address);
    }

    static void Write(SpanWriter<uint8_t>& writer, Option option, IPAddress address)
    {
        (void) writer.Write(option, static_cast<uint8_t>(IPAddress::Length));
        (void) writer.Write(ToSpan(address));
    }

    static void WriteIPHeader(SpanWriter<uint8_t>& writer, uint16_t datagramLength)
    {
        constexpr uint8_t VersionAndLength = 0x45;
        constexpr uint8_t TimeToLive = 64;
        constexpr uint32_t ChecksumOffset = 10;

        Array<uint8_t, IPLength> bytes;
        SpanWriter<uint8_t> header(bytes, Endianness::BigEndian);

        (void) header.Write(VersionAndLength, uint8_t{0}, static_cast<uint16_t>(IPLength + datagramLength));
        (void) header.Write(uint32_t{0}, TimeToLive, Udp, uint16_t{0});
        (void) header.Write(ToSpan(Address));
        (void) header.Write(ToSpan(Everyone));

        SpanReader<uint8_t> reader(bytes, Endianness::BigEndian);
        uint32_t sum = 0;
        uint16_t word = 0;

        while(reader.Read(word) == ReturnCode::Success)
        {
            sum += word;
        }

        sum = (sum & 0xFFFF) + (sum >> 16);
        (void) BinaryPrimitives::WriteBigEndian(bytes.Skip(ChecksumOffset), static_cast<uint16_t>(~sum));

        (void) writer.Write(bytes.AsSpan());
    }
};
