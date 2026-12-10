/**
 * @file
 * @brief BACnet/IP datalink interface and netmask tests
 * @author Steve Karg <skarg@users.sourceforge.net>
 * @date December 2026
 * @copyright SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include <zephyr/net/dummy.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/socket.h>
#include <zephyr/ztest.h>

#include "bacnet/bacdef.h"
#include "bacnet/datalink/bip.h"

/* available when CONFIG_BACDL_BIP_TEST_HOOKS is enabled */
void bip_test_reset(void);

static void dummy_iface_init(struct net_if *iface)
{
    static uint8_t mac[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };

    net_if_set_link_addr(iface, mac, sizeof(mac), NET_LINK_DUMMY);
}

static int dummy_iface_send(const struct device *dev, struct net_pkt *pkt)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(pkt);
    return 0;
}

static struct dummy_api dummy_iface_api = {
    .iface_api.init = dummy_iface_init,
    .send = dummy_iface_send,
};

NET_DEVICE_INIT(
    bacnet_dummy_iface,
    "bacnet_dummy",
    NULL,
    NULL,
    NULL,
    NULL,
    CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,
    &dummy_iface_api,
    DUMMY_L2,
    NET_L2_GET_CTX_TYPE(DUMMY_L2),
    1500);

static void test_before(void *fixture)
{
    struct net_if *iface = net_if_get_default();
    struct net_if_ipv4 *ipv4 = iface ? iface->config.ip.ipv4 : NULL;

    ARG_UNUSED(fixture);
    bip_test_reset();
    if (!ipv4) {
        return;
    }
    for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
        struct net_if_addr *addr = &ipv4->unicast[i].ipv4;

        if (addr->is_used) {
            (void)net_if_ipv4_addr_rm(iface, &addr->address.in_addr);
        }
    }
}

static void test_after(void *fixture)
{
    ARG_UNUSED(fixture);
    bip_test_reset();
}

static void assert_broadcast(const uint8_t expected[IP_ADDRESS_MAX])
{
    BACNET_IP_ADDRESS bip_bcast = { 0 };

    zassert_true(
        bip_get_broadcast_addr(&bip_bcast), "bip_get_broadcast_addr failed");
    zassert_mem_equal(
        bip_bcast.address, expected, IP_ADDRESS_MAX,
        "unexpected broadcast address");
}

ZTEST(bacnet_datalink, test_01_static_ip_preserves_iface_netmask)
{
    struct net_if *iface = net_if_get_default();
    struct in_addr ip_addr = { { { 192, 168, 1, 10 } } };
    struct in_addr expected_mask = { { { 255, 0, 0, 0 } } };
    struct in_addr actual_mask = { 0 };
    BACNET_IP_ADDRESS bip_addr = {
        .address = { 192, 168, 1, 10 },
        .port = 0xBAC0,
    };
    BACNET_IP_ADDRESS bip_bcast = {
        .address = { 192, 255, 255, 255 },
        .port = 0xBAC0,
    };

    zassert_not_null(iface, "default network interface not found");

    /* Pre-configure static IP and netmask on the interface */
    zassert_not_null(
        net_if_ipv4_addr_add(iface, &ip_addr, NET_ADDR_MANUAL, 0),
        "failed to add static IPv4 address");
    zassert_true(
        net_if_ipv4_set_netmask_by_addr(iface, &ip_addr, &expected_mask),
        "failed to set initial IPv4 netmask");

    /* Configure BACnet/IP with address and broadcast only (no subnet prefix) */
    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    zassert_true(
        bip_set_broadcast_addr(&bip_bcast), "bip_set_broadcast_addr failed");

    zassert_true(bip_init(NULL), "bip_init failed");

    /* Interface netmask must not be overwritten with the broadcast address */
    actual_mask = net_if_ipv4_get_netmask_by_addr(iface, &ip_addr);
    zassert_equal(
        actual_mask.s_addr, expected_mask.s_addr,
        "interface netmask corrupted: got 0x%08x expected 0x%08x",
        actual_mask.s_addr, expected_mask.s_addr);
    zassert_equal(bip_get_subnet_prefix(), 8, "unexpected subnet prefix");
    assert_broadcast(bip_bcast.address);

    bip_cleanup();
}

ZTEST(bacnet_datalink, test_02_static_ip_with_subnet_prefix)
{
    struct net_if *iface = net_if_get_default();
    struct in_addr ip_addr = { { { 10, 1, 2, 3 } } };
    struct in_addr expected_mask = { { { 255, 255, 255, 0 } } };
    struct in_addr actual_mask = { 0 };
    BACNET_IP_ADDRESS bip_addr = {
        .address = { 10, 1, 2, 3 },
        .port = 0xBAC0,
    };
    const uint8_t expected_bcast[IP_ADDRESS_MAX] = { 10, 1, 2, 255 };

    zassert_not_null(iface, "default network interface not found");

    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    zassert_true(bip_set_subnet_prefix(24), "bip_set_subnet_prefix failed");

    /* the requested mask is applied during initialization */
    zassert_true(bip_init(NULL), "bip_init failed");

    actual_mask = net_if_ipv4_get_netmask_by_addr(iface, &ip_addr);
    zassert_equal(
        actual_mask.s_addr, expected_mask.s_addr,
        "interface netmask mismatch: got 0x%08x expected 0x%08x",
        actual_mask.s_addr, expected_mask.s_addr);
    assert_broadcast(expected_bcast);
    zassert_equal(bip_get_subnet_prefix(), 24, "unexpected subnet prefix");

    bip_cleanup();
}

ZTEST(bacnet_datalink, test_03_derived_broadcast_follows_address)
{
    BACNET_IP_ADDRESS bip_addr = { .address = { 192, 168, 1, 10 },
                                   .port = 0xBAC0 };
    const uint8_t first_bcast[IP_ADDRESS_MAX] = { 192, 168, 1, 255 };
    const uint8_t second_bcast[IP_ADDRESS_MAX] = { 10, 1, 2, 255 };

    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    zassert_true(bip_set_subnet_prefix(24), "bip_set_subnet_prefix failed");
    assert_broadcast(first_bcast);

    memcpy(bip_addr.address, &(uint8_t[]) { 10, 1, 2, 3 }, IP_ADDRESS_MAX);
    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    bip_set_interface(NULL);

    assert_broadcast(second_bcast);
}

ZTEST(bacnet_datalink, test_04_configured_broadcast_survives_address_change)
{
    BACNET_IP_ADDRESS bip_addr = { .address = { 192, 168, 1, 10 },
                                   .port = 0xBAC0 };
    BACNET_IP_ADDRESS bip_bcast = { .address = { 192, 168, 1, 100 },
                                    .port = 0xBAC0 };

    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    zassert_true(
        bip_set_broadcast_addr(&bip_bcast), "bip_set_broadcast_addr failed");

    memcpy(bip_addr.address, &(uint8_t[]) { 10, 1, 2, 3 }, IP_ADDRESS_MAX);
    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    bip_set_interface(NULL);

    assert_broadcast(bip_bcast.address);
}

ZTEST(bacnet_datalink, test_05_reinit_keeps_interface_configuration)
{
    struct net_if *iface = net_if_get_default();
    struct in_addr ip_addr = { { { 10, 1, 2, 3 } } };
    struct in_addr expected_mask = { { { 255, 255, 255, 0 } } };
    struct in_addr actual_mask = { 0 };
    BACNET_IP_ADDRESS bip_addr = { .address = { 10, 1, 2, 3 }, .port = 0xBAC0 };

    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    zassert_true(bip_set_subnet_prefix(24), "bip_set_subnet_prefix failed");
    zassert_true(bip_init(NULL), "bip_init failed");
    bip_cleanup();

    /* a change made on the interface must not be undone by re-init */
    expected_mask.s4_addr[2] = 0;
    zassert_true(
        net_if_ipv4_set_netmask_by_addr(iface, &ip_addr, &expected_mask),
        "failed to change IPv4 netmask");
    zassert_true(bip_init(NULL), "bip_init failed");
    actual_mask = net_if_ipv4_get_netmask_by_addr(iface, &ip_addr);
    zassert_equal(
        actual_mask.s_addr, expected_mask.s_addr, "netmask was reapplied");

    bip_cleanup();
}

ZTEST(bacnet_datalink, test_06_subnet_prefix_validation)
{
    zassert_false(bip_set_subnet_prefix(0), "prefix 0 must be rejected");
    zassert_false(bip_set_subnet_prefix(33), "prefix 33 must be rejected");

    zassert_true(bip_set_subnet_prefix(1), "prefix 1 failed");
    zassert_equal(bip_get_subnet_prefix(), 1, "expected prefix 1");

    zassert_true(bip_set_subnet_prefix(16), "prefix 16 failed");
    zassert_equal(bip_get_subnet_prefix(), 16, "expected prefix 16");

    zassert_true(bip_set_subnet_prefix(32), "prefix 32 failed");
    zassert_equal(bip_get_subnet_prefix(), 32, "expected prefix 32");
}

ZTEST_SUITE(bacnet_datalink, NULL, NULL, test_before, test_after, NULL);
