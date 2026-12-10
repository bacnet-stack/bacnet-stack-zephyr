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

    bip_set_interface(NULL);

    /* Interface netmask must not be overwritten with the broadcast address */
    actual_mask = net_if_ipv4_get_netmask_by_addr(iface, &ip_addr);
    zassert_equal(
        actual_mask.s_addr, expected_mask.s_addr,
        "interface netmask corrupted: got 0x%08x expected 0x%08x",
        actual_mask.s_addr, expected_mask.s_addr);
    zassert_equal(bip_get_subnet_prefix(), 8, "unexpected subnet prefix");

    zassert_true(
        net_if_ipv4_addr_rm(iface, &ip_addr), "failed to remove IPv4 address");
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
    BACNET_IP_ADDRESS bip_bcast = { 0 };
    const uint8_t expected_bcast[4] = { 10, 1, 2, 255 };

    zassert_not_null(iface, "default network interface not found");

    zassert_true(bip_set_addr(&bip_addr), "bip_set_addr failed");
    zassert_true(bip_set_subnet_prefix(24), "bip_set_subnet_prefix failed");

    bip_set_interface(NULL);

    actual_mask = net_if_ipv4_get_netmask_by_addr(iface, &ip_addr);
    zassert_equal(
        actual_mask.s_addr, expected_mask.s_addr,
        "interface netmask mismatch: got 0x%08x expected 0x%08x",
        actual_mask.s_addr, expected_mask.s_addr);

    zassert_true(
        bip_get_broadcast_addr(&bip_bcast), "bip_get_broadcast_addr failed");
    zassert_mem_equal(
        bip_bcast.address, expected_bcast, sizeof(expected_bcast),
        "unexpected broadcast address");
    zassert_equal(bip_get_subnet_prefix(), 24, "unexpected subnet prefix");

    zassert_true(
        net_if_ipv4_addr_rm(iface, &ip_addr), "failed to remove IPv4 address");
}

ZTEST(bacnet_datalink, test_03_subnet_prefix_validation)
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

ZTEST_SUITE(bacnet_datalink, NULL, NULL, NULL, NULL, NULL);
