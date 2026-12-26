#pragma once

#include "Array.h"
#include "Clock.h"
#include "DateTime.h"
#include "IPEndPoint.h"
#include "SntpPacket.h"
#include "UdpClient.h"

namespace ZCore
{

// Time is as it was at Uptime.
struct SntpTime
{
    DateTime Time;
    TimeSpan Uptime = TimeSpan::Zero();
    TimeSpan Uncertainty = TimeSpan::Zero();
};

// Zephyr 4.3's own SNTP client can't be used: it stamps the question by one clock and the answer by another, and so
// refuses every answer.
class SntpClient
{
public:
    static constexpr uint16_t Port = 123;

    constexpr explicit SntpClient(IPEndPoint server) : _server(server)
    {
    }

    // Busy if the server says to ask less often, and InvalidData if it only answered some other question.
    ReturnCode Query(SntpTime& time, TimeSpan timeout) const
    {
        UdpClient socket;
        Array<uint8_t, SntpPacket::Length> packet;

        auto rc = socket.Open();
        CHECK_RETURN_CODE(rc);

        auto askedAt = Clock::GetUptime();
        auto stamp = static_cast<uint64_t>(askedAt.ToMicroseconds());

        rc = SntpPacket::WriteQuestion(packet, stamp);
        CHECK_RETURN_CODE(rc);

        rc = socket.Send(packet, _server, timeout);
        CHECK_RETURN_CODE(rc);

        auto missing = ReturnCode::Timeout;

        while(true)
        {
            auto left = timeout - (Clock::GetUptime() - askedAt);

            if(left <= TimeSpan::Zero())
            {
                return missing;
            }

            uint32_t received = 0;
            IPEndPoint from;

            rc = socket.Receive(packet, received, from, left);
            auto answeredAt = Clock::GetUptime();

            if(rc == ReturnCode::Timeout)
            {
                return missing;
            }

            // An answer may carry more after its 48 bytes, such as a signature, which Receive calls InvalidLength.
            if(rc != ReturnCode::Success && rc != ReturnCode::InvalidLength)
            {
                return rc;
            }

            if(from != _server)
            {
                continue;
            }

            // It may be a late one, or somebody else's in the server's name.
            if(!SntpPacket::IsAnswerTo(packet.Take(received), stamp))
            {
                missing = ReturnCode::InvalidData;
                continue;
            }

            SntpPacket::Answer answer;
            rc = SntpPacket::ReadAnswer(packet.Take(received), stamp, answer);
            CHECK_RETURN_CODE(rc);

            int64_t unixTime = 0;
            int64_t uncertainty = 0;
            SntpPacket::Resolve(answer, static_cast<int64_t>(stamp), static_cast<int64_t>(answeredAt.ToMicroseconds()), unixTime,
                uncertainty);

            time.Time = DateTime::FromUnixTimeMicroseconds(unixTime);
            time.Uptime = answeredAt;
            time.Uncertainty = TimeSpan::FromMicroseconds(uncertainty);

            return ReturnCode::Success;
        }
    }

private:
    IPEndPoint _server;
};

}
