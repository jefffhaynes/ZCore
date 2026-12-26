#include <zephyr/ztest.h>
#include "DhcpServer.h"
#include "NetworkInterface.h"
#include "TcpListener.h"
#include "Testing/IPAddressTests.h"

using namespace ZCore;

// In WireDevice.c.
extern "C" struct net_if* wire_get_interface(void);

namespace
{
    constexpr uint16_t Port = 9000;
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(1);

    // Longer than the stack keeps a closed connection.
    constexpr TimeSpan Closing = TimeSpan::FromMilliseconds(500);

    // Zephyr waits a second before it asks DHCP for an address.
    constexpr TimeSpan Leasing = TimeSpan::FromSeconds(3);

    constexpr IPAddress Mask(255, 255, 0, 0);
    constexpr IPAddress First(192, 0, 2, 1);
    constexpr IPAddress Second(192, 0, 2, 2);

    // As CONFIG_NET_IPV4_AUTO makes one up.
    constexpr IPAddress LinkLocal(169, 254, 7, 7);

    bool HasAddress(IPAddress address, IPAddress mask = Mask)
    {
        auto native = NetworkHelper::ToNative(address);
        auto interface = NetworkInterface::GetDefault().GetInterface();

        return net_if_ipv4_addr_lookup(&native, nullptr) != nullptr
            && NetworkHelper::FromNative(net_if_ipv4_get_netmask_by_addr(interface, &native)) == mask;
    }

    // Not the default, which has the loopback address.
    NetworkInterface GetWire()
    {
        return NetworkInterface(wire_get_interface());
    }

    void CleanUp(void*)
    {
        (void) GetWire().StopDhcp();
        DhcpServer::IsOn = false;
        DhcpServer::TimeServer = Nullable<IPAddress>();

        // As after a restart. Zephyr would ask for the same address again, and in some versions for nothing else.
        auto& lease = GetWire().GetInterface()->config.dhcpv4;
        lease.requested_ip = {};
        lease.ntp_addr = {};

        for(auto address : { First, Second, LinkLocal })
        {
            auto native = NetworkHelper::ToNative(address);
            net_if_ipv4_addr_rm(NetworkInterface::GetDefault().GetInterface(), &native);
            net_if_ipv4_addr_rm(GetWire().GetInterface(), &native);
        }
    }

    struct Connection
    {
        TcpListener Listener{ Port };
        TcpClient Client;
        TcpClient Accepted;

        ReturnCode Open(IPAddress address)
        {
            auto rc = Listener.Start();
            CHECK_RETURN_CODE(rc);

            rc = Client.Connect(IPEndPoint(address, Port));
            CHECK_RETURN_CODE(rc);

            return Listener.Accept(Accepted, Patience);
        }
    };
}

ZTEST_SUITE(network_interface, nullptr, nullptr, nullptr, CleanUp, nullptr);

ZTEST(network_interface, test_an_address_replaces_the_one_before)
{
    auto interface = NetworkInterface::GetDefault();

    zassert_equal(interface.SetAddress(First, Mask), ReturnCode::Success);
    zassert_true(HasAddress(First));

    zassert_equal(interface.SetAddress(Second, Mask), ReturnCode::Success);
    zassert_true(HasAddress(Second));
    zassert_false(HasAddress(First), "both addresses at once");
}

ZTEST(network_interface, test_an_address_in_use_stays)
{
    auto interface = NetworkInterface::GetDefault();
    zassert_equal(interface.SetAddress(First, Mask), ReturnCode::Success);

    {
        Connection connection;
        zassert_equal(connection.Open(First), ReturnCode::Success);

        // Twice, as each try takes the address away and puts it back.
        zassert_equal(interface.SetAddress(Second, Mask), ReturnCode::Busy);
        zassert_equal(interface.SetAddress(Second, Mask), ReturnCode::Busy);
        zassert_true(HasAddress(First));
    }

    Clock::Sleep(Closing);
    zassert_true(HasAddress(First), "the address went with its last connection");
    zassert_false(HasAddress(Second));

    zassert_equal(interface.SetAddress(Second, Mask), ReturnCode::Success);
    zassert_true(HasAddress(Second));
    zassert_false(HasAddress(First), "both addresses at once");
}

ZTEST(network_interface, test_an_address_in_use_can_be_set_again)
{
    constexpr IPAddress newMask(255, 255, 255, 0);

    auto interface = NetworkInterface::GetDefault();
    zassert_equal(interface.SetAddress(First, Mask), ReturnCode::Success);

    {
        Connection connection;
        zassert_equal(connection.Open(First), ReturnCode::Success);
        zassert_equal(interface.SetAddress(First, newMask), ReturnCode::Success);
    }

    Clock::Sleep(Closing);
    zassert_true(HasAddress(First, newMask));
}

ZTEST(network_interface, test_a_made_up_address_counts_until_theres_another)
{
    constexpr TimeSpan Soon = TimeSpan::FromMilliseconds(100);

    auto interface = GetWire();
    auto native = NetworkHelper::ToNative(LinkLocal);
    IPAddress address;

    zassert_equal(interface.GetAddress(address), ReturnCode::NotFound);
    zassert_not_null(net_if_ipv4_addr_add(interface.GetInterface(), &native, NET_ADDR_AUTOCONF, 0));

    zassert_equal(interface.GetAddress(address), ReturnCode::Success);
    zassert_true(address == LinkLocal);

    zassert_equal(interface.WaitForAddress(address, Soon), ReturnCode::Timeout);
    zassert_equal(interface.WaitForAddress(address, Soon, LinkLocalAddress::Accept), ReturnCode::Success);
    zassert_true(address == LinkLocal);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    zassert_equal(interface.WaitForAddress(address, Soon, false), ReturnCode::Timeout);
    zassert_equal(interface.WaitForAddress(address, Soon, true), ReturnCode::Success);
#pragma GCC diagnostic pop

    zassert_equal(interface.SetAddress(First, Mask), ReturnCode::Success);
    zassert_equal(interface.GetAddress(address), ReturnCode::Success);
    zassert_true(address == First);

    address = IPAddress::Any();
    zassert_equal(interface.WaitForAddress(address, Soon), ReturnCode::Success);
    zassert_true(address == First);
}

ZTEST(network_interface, test_dhcp_gives_a_time_server)
{
    auto interface = GetWire();
    IPAddress address;
    IPAddress server;

    DhcpServer::IsOn = true;
    DhcpServer::TimeServer = IPAddress(198, 51, 100, 123);
    zassert_equal(interface.GetTimeServer(server), ReturnCode::NotFound);

    zassert_equal(interface.StartDhcp(), ReturnCode::Success);
    zassert_equal(interface.WaitForAddress(address, Leasing), ReturnCode::Success);
    zassert_true(address == DhcpServer::Lease);

    zassert_equal(interface.GetTimeServer(server), ReturnCode::Success);
    zassert_true(server == DhcpServer::TimeServer.GetValue());

    // Not every version of Zephyr asks for it again.
    zassert_equal(interface.StopDhcp(), ReturnCode::Success);
    zassert_equal(interface.StartDhcp(), ReturnCode::Success);
    zassert_equal(interface.WaitForAddress(address, Leasing), ReturnCode::Success);

    zassert_equal(interface.GetTimeServer(server), ReturnCode::Success);
    zassert_true(server == DhcpServer::TimeServer.GetValue());
}

ZTEST(network_interface, test_dhcp_can_have_no_time_server)
{
    auto interface = GetWire();
    IPAddress address;
    IPAddress server;

    DhcpServer::IsOn = true;
    zassert_equal(interface.StartDhcp(), ReturnCode::Success);
    zassert_equal(interface.WaitForAddress(address, Leasing), ReturnCode::Success);

    zassert_equal(interface.GetTimeServer(server), ReturnCode::NotFound);
    zassert_true(server == IPAddress::Any());
}
