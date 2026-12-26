#include <zephyr/drivers/ptp_clock.h>
#include <zephyr/net/ethernet.h>
#include <zephyr/net/net_if.h>
#include <zephyr/version.h>

/*
 * The device of a second network interface, whose driver is in UdpClientTests.cpp. It's in C because
 * ETH_NET_DEVICE_INIT doesn't compile as C++.
 */

int wire_send(const struct device *device, struct net_pkt *packet);
int wire_get_time(const struct device *device, struct net_ptp_time *time);

static void wire_start(struct net_if *interface)
{
	/* Zephyr asserts that an interface has one. This is from the range for documentation, RFC 7042. */
	static uint8_t address[] = { 0x00, 0x00, 0x5e, 0x00, 0x53, 0x01 };

	net_if_set_link_addr(interface, address, sizeof(address), NET_LINK_ETHERNET);
	ethernet_init(interface);
}

/* From 4.5 a driver says that it has a PTP clock by giving it. */
#if ZEPHYR_VERSION_CODE < ZEPHYR_VERSION(4, 5, 0)
static enum ethernet_hw_caps wire_get_capabilities(const struct device *device)
{
	return ETHERNET_PTP;
}
#endif

static DEVICE_API(ptp_clock, wire_clock_api) = {
	.get = wire_get_time,
};

DEVICE_DEFINE(wire_clock, "wire_clock", NULL, NULL, NULL, NULL, POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,
	      &wire_clock_api);

static const struct device *wire_get_clock(const struct device *device
#if ZEPHYR_VERSION_CODE >= ZEPHYR_VERSION(4, 5, 0)
	, struct net_if *interface
#endif
)
{
	return DEVICE_GET(wire_clock);
}

static const struct ethernet_api wire_api = {
	.iface_api.init = wire_start,
#if ZEPHYR_VERSION_CODE < ZEPHYR_VERSION(4, 5, 0)
	.get_capabilities = wire_get_capabilities,
#endif
	.get_ptp_clock = wire_get_clock,
	.send = wire_send,
};

/* Named to sort after the loopback interface, which stays the default as the first. */
ETH_NET_DEVICE_INIT(wire, "wire", NULL, NULL, NULL, NULL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &wire_api,
		    NET_ETH_MTU);

struct net_if *wire_get_interface(void)
{
	return net_if_lookup_by_dev(DEVICE_GET(wire));
}
