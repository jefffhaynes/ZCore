#pragma once

#include <zephyr/net/net_if.h>
#include "NetworkHelper.h"
#include "Clock.h"
#include "LinkLocalAddress.h"
#include "ReturnCode.h"
#include "Span.h"

#if defined(CONFIG_NET_DHCPV4)
#include <zephyr/net/dhcpv4.h>
#endif

#if !defined(CONFIG_NET_IPV4)
#error "NetworkInterface needs CONFIG_NETWORKING and CONFIG_NET_IPV4"
#endif

namespace ZCore
{

class NetworkInterface
{
public:
    constexpr explicit NetworkInterface(struct net_if* interface) : _interface(interface)
    {
    }

    static NetworkInterface GetDefault()
    {
        return NetworkInterface(net_if_get_default());
    }

    static NetworkInterface FromDevice(const struct device* device)
    {
        return NetworkInterface(net_if_lookup_by_dev(device));
    }

    constexpr struct net_if* GetInterface() const
    {
        return _interface;
    }

    constexpr bool Exists() const
    {
        return _interface != nullptr;
    }

    bool IsUp() const
    {
        return net_if_is_up(_interface);
    }

    bool HasCarrier() const
    {
        return net_if_is_carrier_ok(_interface);
    }

    Span<const uint8_t> GetPhysicalAddress() const
    {
        if(!Exists())
        {
            return Span<const uint8_t>();
        }

        auto* address = net_if_get_link_addr(_interface);

        // Take keeps it inside the array, whatever length the stack reports.
        return Span<const uint8_t>(address->addr).Take(address->len);
    }

    // Busy if a connection still uses the address set here before, which then stays.
    ReturnCode SetAddress(IPAddress address, IPAddress subnetMask) const
    {
        if(!Exists())
        {
            return ReturnCode::InvalidState;
        }

        Replacement replacement = { .Address = address };
        net_if_ipv4_addr_foreach(_interface, RemoveReplaced, &replacement);

        if(replacement.IsBlocked)
        {
            return ReturnCode::Busy;
        }

        auto native = NetworkHelper::ToNative(address);
        auto nativeMask = NetworkHelper::ToNative(subnetMask);

        if(net_if_ipv4_addr_add(_interface, &native, NET_ADDR_MANUAL, 0) == nullptr)
        {
            return ReturnCode::OutOfMemory;
        }

        return net_if_ipv4_set_netmask_by_addr(_interface, &native, &nativeMask) ? ReturnCode::Success
            : ReturnCode::InvalidOperation;
    }

    ReturnCode SetGateway(IPAddress gateway) const
    {
        if(!Exists())
        {
            return ReturnCode::InvalidState;
        }

        // The stack drops the gateway silently when CONFIG_NET_IF_MAX_IPV4_COUNT is too few interfaces.
        if(net_if_config_ipv4_get(_interface, nullptr) < 0)
        {
            return ReturnCode::OutOfMemory;
        }

        auto native = NetworkHelper::ToNative(gateway);
        net_if_ipv4_set_gw(_interface, &native);

        return ReturnCode::Success;
    }

#if defined(CONFIG_NET_DHCPV4)
    // The address arrives later: see WaitForAddress.
    ReturnCode StartDhcp() const
    {
        if(!Exists())
        {
            return ReturnCode::InvalidState;
        }

        net_dhcpv4_start(_interface);

        return ReturnCode::Success;
    }

    ReturnCode StopDhcp() const
    {
        if(!Exists())
        {
            return ReturnCode::InvalidState;
        }

        net_dhcpv4_stop(_interface);

        return ReturnCode::Success;
    }
#endif

#if defined(CONFIG_NET_DHCPV4_OPTION_NTP_SERVER)
    // The last that DHCP gave, to ask with an SntpClient. Zephyr keeps it when DHCP stops, or a later lease has none.
    bool TryGetTimeServer(IPAddress& address) const
    {
        if(!Exists())
        {
            return false;
        }

        auto server = NetworkHelper::FromNative(_interface->config.dhcpv4.ntp_addr);

        if(server == IPAddress::Any())
        {
            return false;
        }

        address = server;

        return true;
    }

    ReturnCode GetTimeServer(IPAddress& address) const
    {
        return TryGetTimeServer(address) ? ReturnCode::Success : ReturnCode::NotFound;
    }
#endif

    // The one that CONFIG_NET_IPV4_AUTO made up (169.254.x.x) if there's no other.
    bool TryGetAddress(IPAddress& address) const
    {
        return TryGetAddress(address, LinkLocalAddress::Accept);
    }

    ReturnCode GetAddress(IPAddress& address) const
    {
        return TryGetAddress(address) ? ReturnCode::Success : ReturnCode::NotFound;
    }

    // Holds out for more than a 169.254 address unless told to accept one, as DHCP may take longer than making one up.
    ReturnCode WaitForAddress(IPAddress& address, TimeSpan timeout,
        LinkLocalAddress linkLocal = LinkLocalAddress::Ignore) const
    {
        auto start = Clock::GetUptime();

        while(!IsUp() || !TryGetAddress(address, linkLocal))
        {
            if(Clock::GetUptime() - start > timeout)
            {
                return ReturnCode::Timeout;
            }

            Clock::Sleep(PollInterval);
        }

        return ReturnCode::Success;
    }

    [[deprecated("Pass a LinkLocalAddress, or nothing to ignore one.")]]
    ReturnCode WaitForAddress(IPAddress& address, TimeSpan timeout, bool acceptsLinkLocal) const
    {
        return WaitForAddress(address, timeout, acceptsLinkLocal ? LinkLocalAddress::Accept : LinkLocalAddress::Ignore);
    }

private:
    static constexpr TimeSpan PollInterval = TimeSpan::FromMilliseconds(20);

    struct net_if* _interface;

    bool TryGetAddress(IPAddress& address, LinkLocalAddress linkLocal) const
    {
        auto* native = net_if_ipv4_get_global_addr(_interface, NET_ADDR_PREFERRED);

        if(native == nullptr && linkLocal == LinkLocalAddress::Accept)
        {
            native = net_if_ipv4_get_ll(_interface, NET_ADDR_PREFERRED);
        }

        if(native == nullptr)
        {
            return false;
        }

        address = NetworkHelper::FromNative(*native);

        return true;
    }

    struct Replacement
    {
        IPAddress Address;
        bool IsBlocked = false;
    };

    static void RemoveReplaced(struct net_if* interface, struct net_if_addr* address, void* data)
    {
        // A copy: removing the entry clears the address it holds.
        auto native = address->address.in_addr;
        auto& replacement = *static_cast<Replacement*>(data);

        if(address->addr_type != NET_ADDR_MANUAL || NetworkHelper::FromNative(native) == replacement.Address)
        {
            return;
        }

        auto nativeMask = net_if_ipv4_get_netmask_by_addr(interface, &native);

        if(!net_if_ipv4_addr_rm(interface, &native))
        {
            // The stack keeps an address that's in use, but would drop it with the last connection. Adding it
            // again takes the removal back. The mask is in case that connection has just closed.
            net_if_ipv4_addr_add(interface, &native, NET_ADDR_MANUAL, 0);
            net_if_ipv4_set_netmask_by_addr(interface, &native, &nativeMask);
            replacement.IsBlocked = true;
        }
    }
};

}
