#include <zephyr/net/dummy.h>
#include <zephyr/net/net_if.h>

/*
 * The device of a second network interface, whose driver is in UdpClientTests.cpp. It's in C because
 * NET_DEVICE_INIT doesn't compile as C++.
 */

int wire_send(const struct device *device, struct net_pkt *packet);

static void wire_start(struct net_if *interface)
{
	/* Zephyr asserts that an interface has one. This is from the range for documentation, RFC 7042. */
	static uint8_t address[] = { 0x00, 0x00, 0x5e, 0x00, 0x53, 0x01 };

	net_if_set_link_addr(interface, address, sizeof(address), NET_LINK_DUMMY);
}

static const struct dummy_api wire_api = {
	.iface_api.init = wire_start,
	.send = wire_send,
};

/* Named to sort after the loopback interface, which stays the default as the first. */
NET_DEVICE_INIT(wire, "wire", NULL, NULL, NULL, NULL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &wire_api, DUMMY_L2,
		NET_L2_GET_CTX_TYPE(DUMMY_L2), 1500);

struct net_if *wire_get_interface(void)
{
	return net_if_lookup_by_dev(DEVICE_GET(wire));
}
