#include <zephyr/ztest.h>
#include "NetworkInterface.h"
#include "TcpListener.h"
#include "Testing/IPAddressTests.h"

namespace
{
    constexpr uint16_t Port = 9000;
    constexpr TimeSpan Patience = TimeSpan::FromSeconds(1);

    // Longer than the stack keeps a closed connection.
    constexpr TimeSpan Closing = TimeSpan::FromMilliseconds(500);

    constexpr IPAddress Mask(255, 255, 0, 0);
    constexpr IPAddress First(192, 0, 2, 1);
    constexpr IPAddress Second(192, 0, 2, 2);

    bool HasAddress(IPAddress address, IPAddress mask = Mask)
    {
        auto native = NetworkHelper::ToNative(address);
        auto interface = NetworkInterface::GetDefault().GetInterface();

        return net_if_ipv4_addr_lookup(&native, nullptr) != nullptr
            && NetworkHelper::FromNative(net_if_ipv4_get_netmask_by_addr(interface, &native)) == mask;
    }

    void RemoveAddresses(void*)
    {
        for(auto address : { First, Second })
        {
            auto native = NetworkHelper::ToNative(address);
            net_if_ipv4_addr_rm(NetworkInterface::GetDefault().GetInterface(), &native);
        }
    }

    // A connection from an address of the interface's to itself.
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

ZTEST_SUITE(network_interface, nullptr, nullptr, nullptr, RemoveAddresses, nullptr);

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
