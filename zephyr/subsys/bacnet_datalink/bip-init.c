/**
 * @file
 * @brief Datalink for BACnet/IPv4
 * @author Steve Karg
 * @date August 2024
 * @copyright SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <stdbool.h>
#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/socket.h>
#include <zephyr/version.h>
/* BACnet Stack defines - first */
#include "bacnet/bacdef.h"
/* BACnet Stack API */
#include "bacnet/bacdcode.h"
#include "bacnet/bacint.h"
#include "bacnet/datalink/bip.h"
#include "bacnet/basic/sys/debug.h"
#include "bacnet/basic/bbmd/h_bbmd.h"

/* Logging module registration is already done in ports/zephyr/main.c */
#include "bacnet_osif/bacnet_log.h"
LOG_MODULE_DECLARE(bacnet, CONFIG_BACNETSTACK_LOG_LEVEL);

#define THIS_FILE "bip-init.c"

/* zephyr sockets */
static int BIP_Socket = -1;
static int BIP_Broadcast_Socket = -1;

/* NOTE: we store address and port in network byte order
   since BACnet/IP uses network byte order for all address byte arrays
*/
/* port to use - stored here in network byte order */
static uint16_t BIP_Port = htons(CONFIG_BACDL_BIP_PORT);
/* IP address - stored here in network byte order */
static struct in_addr BIP_Address;
/* IP broadcast address - stored here in network byte order */
static struct in_addr BIP_Broadcast_Addr;
/* IP netmask - stored here in network byte order */
static struct in_addr BIP_Netmask;
/* true when the netmask was configured by bip_set_subnet_prefix() */
static bool BIP_Netmask_Configured;
/* true when the broadcast was configured by bip_set_broadcast_addr() */
static bool BIP_Broadcast_Configured;
/* true when the address was applied to the network interface */
static bool BIP_Interface_Configured;

/* Used by inet_ntoa */
#if CONFIG_BACNETSTACK_LOG_LEVEL
static char ipv4_addr_str[16] = { 0 };
#else
static char ipv4_addr_str[] = "";
#endif

/**
 * @brief Print the IPv4 address with debug info
 * @param str - debug info string
 * @param addr - IPv4 address
 */
static void debug_print_ipv4(
    const char *str,
    const struct in_addr *addr,
    const unsigned int port,
    const unsigned int count)
{
    LOG_DBG(
        "%s %s:%hu (%u bytes)", str,
        net_addr_ntop(AF_INET, addr, ipv4_addr_str, sizeof(ipv4_addr_str)),
        ntohs(port), count);
}

/**
 * @brief Set the BACnet IPv4 UDP port number
 * @param port - IPv4 UDP port number - in host byte order
 */
void bip_set_port(uint16_t port)
{
    BIP_Port = htons(port);
}

/**
 * @brief Get the BACnet IPv4 UDP port number
 * @return IPv4 UDP port number - in host byte order
 */
uint16_t bip_get_port(void)
{
    return ntohs(BIP_Port);
}

/**
 * @brief Get the IPv4 address for my interface. Used for sending src address.
 * @param addr - BACnet datalink address
 */
void bip_get_my_address(BACNET_ADDRESS *addr)
{
    unsigned int i = 0;

    if (addr) {
        addr->mac_len = BIP_ADDRESS_MAX; /* 6 */
        memcpy(&addr->mac[0], &BIP_Address.s_addr, IP_ADDRESS_MAX); /* 4 */
        memcpy(&addr->mac[IP_ADDRESS_MAX], &BIP_Port, sizeof(BIP_Port));
        /* local only, no routing */
        addr->net = 0;
        /* no SLEN */
        addr->len = 0;
        for (i = 0; i < MAX_MAC_LEN; i++) {
            /* no SADR */
            addr->adr[i] = 0;
        }
    }
}

/**
 * Get the IPv4 broadcast address for my interface.
 *
 * @param addr - BACnet datalink address
 */

void bip_get_broadcast_address(BACNET_ADDRESS *dest)
{
    int i = 0;

    if (dest) {
        dest->mac_len = BIP_ADDRESS_MAX;
        memcpy(&dest->mac[0], &BIP_Broadcast_Addr.s_addr, IP_ADDRESS_MAX);
        memcpy(&dest->mac[IP_ADDRESS_MAX], &BIP_Port, sizeof(BIP_Port));
        dest->net = BACNET_BROADCAST_NETWORK;
        dest->len = 0;
        for (i = 0; i < MAX_MAC_LEN; i++) {
            dest->adr[i] = 0;
        }
    }
    return;
}

/**
 * @brief Derive the broadcast address from the address and netmask,
 *  unless the broadcast address was explicitly configured
 */
static void bip_update_derived_broadcast(void)
{
    if (BIP_Broadcast_Configured) {
        return;
    }
    if ((BIP_Address.s_addr != 0) && (BIP_Netmask.s_addr != 0)) {
        BIP_Broadcast_Addr.s_addr = BIP_Address.s_addr | ~BIP_Netmask.s_addr;
    } else {
        BIP_Broadcast_Addr.s_addr = 0;
    }
}

/**
 * @brief Set the BACnet/IP address
 * @param addr - network IPv4 address
 * @return true if the address was set
 */
bool bip_set_addr(const BACNET_IP_ADDRESS *addr)
{
    if (addr) {
        if (memcmp(&BIP_Address.s_addr, &addr->address[0], IP_ADDRESS_MAX) !=
            0) {
            memcpy(&BIP_Address.s_addr, &addr->address[0], IP_ADDRESS_MAX);
            /* the new address must be applied to the interface */
            BIP_Interface_Configured = false;
            if (!BIP_Netmask_Configured) {
                /* a learned netmask belongs to the previous address */
                BIP_Netmask.s_addr = 0;
            }
            bip_update_derived_broadcast();
        }
        BIP_Port = htons(addr->port);
        return true;
    }
    return false;
}

/**
 * @brief Get the BACnet/IP address
 * @param addr - network IPv4 address (in network byte order)
 * @return true if the address was retrieved
 */
bool bip_get_addr(BACNET_IP_ADDRESS *addr)
{
    if (addr) {
        memcpy(&addr->address[0], &BIP_Address.s_addr, IP_ADDRESS_MAX);
        addr->port = ntohs(BIP_Port);
        return true;
    }
    return false;
}

/**
 * @brief Set the BACnet/IP address
 * @param addr - network IPv4 address
 * @return true if the address was set
 */
bool bip_set_broadcast_addr(const BACNET_IP_ADDRESS *addr)
{
    if (addr) {
        memcpy(&BIP_Broadcast_Addr.s_addr, &addr->address[0], IP_ADDRESS_MAX);
        BIP_Broadcast_Configured = true;
        return true;
    }
    return false;
}

/**
 * Get the BACnet/IP address
 *
 * @return BACnet/IP address
 */
bool bip_get_broadcast_addr(BACNET_IP_ADDRESS *addr)
{
    if (addr) {
        memcpy(&addr->address[0], &BIP_Broadcast_Addr.s_addr, IP_ADDRESS_MAX);
        addr->port = ntohs(BIP_Port);
        return true;
    }
    return false;
}

/**
 * @brief Set the BACnet/IP subnet mask CIDR prefix
 * @param prefix - subnet mask CIDR prefix 1..32
 * @return true if the subnet mask CIDR prefix is set
 */
bool bip_set_subnet_prefix(uint8_t prefix)
{
    uint32_t mask = 0;

    if ((prefix == 0) || (prefix > 32)) {
        return false;
    }

    mask = (prefix == 32) ? UINT32_MAX : (UINT32_MAX << (32 - prefix));
    BIP_Netmask.s_addr = htonl(mask);
    BIP_Netmask_Configured = true;

    if (BIP_Address.s_addr != 0) {
        /* the prefix replaces any previously configured broadcast */
        BIP_Broadcast_Configured = false;
        bip_update_derived_broadcast();
    }

    return true;
}

/**
 * @brief Get the BACnet/IP subnet mask CIDR prefix
 * @return subnet mask CIDR prefix 1..32, or 0 if not set or non-contiguous
 */
uint8_t bip_get_subnet_prefix(void)
{
    uint32_t mask = 0;
    uint8_t prefix = 0;

    mask = ntohl(BIP_Netmask.s_addr);
    if (mask == 0) {
        return 0;
    }

    while ((mask & 0x80000000U) != 0) {
        prefix++;
        mask = mask << 1;
    }

    if (mask != 0) {
        /* non-contiguous netmask */
        return 0;
    }

    return prefix;
}

/**
 * The send function for BACnet/IP driver layer
 *
 * @param dest - Points to a BACNET_IP_ADDRESS structure containing the
 *  destination address.
 * @param mtu - the bytes of data to send
 * @param mtu_len - the number of bytes of data to send
 *
 * @return Upon successful completion, returns the number of bytes sent.
 *  Otherwise, -1 shall be returned and errno set to indicate the error.
 */
int bip_send_mpdu(
    const BACNET_IP_ADDRESS *dest, const uint8_t *mtu, uint16_t mtu_len)
{
    struct sockaddr_in bip_dest = { 0 };

    /* assumes that the driver has already been initialized */
    if (BIP_Socket < 0) {
        LOG_ERR("%s:%d - Socket not initialized!", THIS_FILE, __LINE__);
        return BIP_Socket;
    }

    /* load destination IP address */
    bip_dest.sin_family = AF_INET;
    memcpy(&bip_dest.sin_addr.s_addr, &dest->address[0], IP_ADDRESS_MAX);
    bip_dest.sin_port = htons(dest->port);

    /* Send the packet */
    debug_print_ipv4(
        "Sending MPDU->", &bip_dest.sin_addr, bip_dest.sin_port, mtu_len);
    return zsock_sendto(
        BIP_Socket, (char *)mtu, mtu_len, 0, (struct sockaddr *)&bip_dest,
        sizeof(struct sockaddr));
}

/**
 * BACnet/IP Datalink Receive handler.
 *
 * @param src - returns the source address
 * @param npdu - returns the NPDU buffer
 * @param max_npdu -maximum size of the NPDU buffer
 * @param timeout - number of milliseconds to wait for a packet
 *
 * @return Number of bytes received, or 0 if none or timeout.
 */
uint16_t bip_receive(
    BACNET_ADDRESS *src, uint8_t *npdu, uint16_t max_npdu, unsigned timeout)
{
    uint16_t npdu_len = 0; /* return value */
    zsock_fd_set read_fds;
    int max = 0;
    struct zsock_timeval select_timeout;
    struct sockaddr_in sin = { 0 };
    BACNET_IP_ADDRESS addr = { 0 };
    socklen_t sin_len = sizeof(sin);
    int received_bytes = 0;
    int offset = 0;
    uint16_t i = 0;
    int socket;

    /* Make sure the socket is open */
    if (BIP_Socket < 0) {
        return 0;
    }

    /* we could just use a non-blocking socket, but that consumes all
       the CPU time.  We can use a timeout; it is only supported as
       a select. */
    if (timeout >= 1000U) {
        select_timeout.tv_sec = timeout / 1000U;
        select_timeout.tv_usec =
            1000U * (timeout - select_timeout.tv_sec * 1000U);
    } else {
        select_timeout.tv_sec = 0;
        select_timeout.tv_usec = 1000U * timeout;
    }
    ZSOCK_FD_ZERO(&read_fds);
    ZSOCK_FD_SET(BIP_Socket, &read_fds);
    ZSOCK_FD_SET(BIP_Broadcast_Socket, &read_fds);

    max = BIP_Socket > BIP_Broadcast_Socket ? BIP_Socket : BIP_Broadcast_Socket;

    /* see if there is a packet for us */
    if (zsock_select(max + 1, &read_fds, NULL, NULL, &select_timeout) > 0) {
        socket = ZSOCK_FD_ISSET(BIP_Socket, &read_fds) ? BIP_Socket
                                                       : BIP_Broadcast_Socket;
        received_bytes = zsock_recvfrom(
            socket, (char *)&npdu[0], max_npdu, 0, (struct sockaddr *)&sin,
            &sin_len);
    } else {
        return 0;
    }

    /* See if there is a problem */
    if (received_bytes < 0) {
        LOG_WRN(
            "%s:%d - RX zsock_recvfrom() error: %d", THIS_FILE, __LINE__,
            received_bytes);
        return 0;
    }
    /* no problem, just no bytes */
    if (received_bytes == 0) {
        return 0;
    }
    /* the signature of a BACnet/IP packet */
    if (npdu[0] != BVLL_TYPE_BACNET_IP) {
        LOG_WRN("%s:%d - RX bad packet", THIS_FILE, __LINE__);
        return 0;
    }

    /* Data link layer addressing between B/IPv4 nodes consists of a 32-bit
       IPv4 address followed by a two-octet UDP port number (both of which
       shall be transmitted with the most significant octet first). This
       address shall be referred to as a B/IPv4 address.
    */

    memcpy(&addr.address[0], &sin.sin_addr.s_addr, IP_ADDRESS_MAX);
    addr.port = ntohs(sin.sin_port);

    debug_print_ipv4(
        "Received MPDU->", &sin.sin_addr, sin.sin_port, received_bytes);
    /* pass the packet into the BBMD handler */
    offset = socket == BIP_Socket
        ? bvlc_handler(&addr, src, npdu, received_bytes)
        : bvlc_broadcast_handler(&addr, src, npdu, received_bytes);
    if (offset > 0) {
        npdu_len = received_bytes - offset;
        debug_print_ipv4(
            "Received NPDU->", &sin.sin_addr, sin.sin_port, npdu_len);
        if (npdu_len <= max_npdu) {
            /* shift the buffer to return a valid NPDU */
            for (i = 0; i < npdu_len; i++) {
                npdu[i] = npdu[offset + i];
            }
        } else {
            LOG_WRN("%s:%d - NPDU dropped!", THIS_FILE, __LINE__);
            npdu_len = 0;
        }
    }

    return npdu_len;
}

/**
 * The common send function for BACnet/IP application layer
 *
 * @param dest - Points to a #BACNET_ADDRESS structure containing the
 *  destination address.
 * @param npdu_data - Points to a BACNET_NPDU_DATA structure containing the
 *  destination network layer control flags and data.
 * @param mtu - the bytes of data to send
 * @param mtu_len - the number of bytes of data to send
 * @return Upon successful completion, returns the number of bytes sent.
 *  Otherwise, -1 shall be returned and errno set to indicate the error.
 */
int bip_send_pdu(
    BACNET_ADDRESS *dest,
    BACNET_NPDU_DATA *npdu_data,
    uint8_t *pdu,
    unsigned pdu_len)
{
    return bvlc_send_pdu(dest, npdu_data, pdu, pdu_len);
}

#if ZEPHYR_VERSION_CODE >= ZEPHYR_VERSION(4, 2, 0)
typedef uint64_t mgmt_event_t;
#else
typedef uint32_t mgmt_event_t;
#endif

struct wait_data {
    struct k_sem sem;
    struct net_mgmt_event_callback cb;
    struct net_if *iface;
};

static int ipv4_address_index(struct net_if *iface)
{
    struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;

    if (!ipv4) {
        return -1;
    }
    for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
        struct net_if_addr *addr = &ipv4->unicast[i].ipv4;

#if defined(CONFIG_BACDL_BIP_ADDRESS_INDEX)
        if (i != CONFIG_BACDL_BIP_ADDRESS_INDEX) {
            continue;
        }
#endif
        if (!addr->is_used || addr->address.family != AF_INET ||
            addr->address.in_addr.s_addr == 0) {
            continue;
        }
#if defined(CONFIG_NET_DHCPV4)
        if (addr->addr_type != NET_ADDR_DHCP) {
            continue;
        }
#endif
        return i;
    }
    return -1;
}

static void event_cb_handler(
    struct net_mgmt_event_callback *cb,
    mgmt_event_t mgmt_event,
    struct net_if *iface)
{
    struct wait_data *wait = CONTAINER_OF(cb, struct wait_data, cb);

    if (iface == wait->iface && mgmt_event == NET_EVENT_IPV4_ADDR_ADD) {
        k_sem_give(&wait->sem);
    }
}

static int wait_for_ipv4_address(struct net_if *iface)
{
    struct wait_data wait = { .iface = iface };
    int index;

    k_sem_init(&wait.sem, 0, 1);
    net_mgmt_init_event_callback(
        &wait.cb, event_cb_handler, NET_EVENT_IPV4_ADDR_ADD);
    net_mgmt_add_event_callback(&wait.cb);

    /* Subscribe before checking the address or starting DHCP to avoid missed
     * events. */
    index = ipv4_address_index(iface);
#if defined(CONFIG_NET_DHCPV4)
    if (index < 0) {
        LOG_INF("Starting DHCP to obtain IP address");
        net_dhcpv4_start(iface);
    }
#endif
    while (index < 0) {
        k_sem_take(&wait.sem, K_FOREVER);
        index = ipv4_address_index(iface);
    }

    net_mgmt_del_event_callback(&wait.cb);
    return index;
}

/** Gets the local IP address and local broadcast address from the system,
 *  and saves it into the BACnet/IP data structures.
 *
 * @param ifname [in] The named interface to use for the network layer.
 *        Eg, for Linux, ifname is eth0, ath0, arc0, and others.
 */
void bip_set_interface(const char *ifname)
{
    char hr_addr[NET_IPV4_ADDR_LEN];
    struct net_if *iface = 0;
    int index = -1;
    uint8_t x = 0;
    BACNET_IP_ADDRESS unicast = { 0 };
    BACNET_IP_ADDRESS broadcast = { 0 };

    /* Network byte order */
    unicast.port = ntohs(BIP_Port);
    broadcast.port = ntohs(BIP_Port);
    LOG_INF("bip_set_interface()");
    LOG_INF("UDP port: %d", unicast.port);
    if (ifname) {
        index = atoi(ifname);
        /* if index is zero, discern between "0" and a parse error */
        if (!index && (strcmp(ifname, "0") != 0)) {
            LOG_ERR(
                "%s:%d - Argument must parse to an integer", THIS_FILE,
                __LINE__);
        } else {
            iface = net_if_get_by_index(index);
            if (iface) {
                LOG_INF("Using iface %d", index);
            } else {
                LOG_ERR(
                    "%s:%d - No iface at index %d", THIS_FILE, __LINE__, index);
            }
        }
    }
    if (index == -1) {
        LOG_INF(
            "%s:%d - No valid interface specified - using default ", THIS_FILE,
            __LINE__);
        iface = net_if_get_default();
    }
    if (iface) {
        LOG_INF("Interface set.");
        if (!net_if_is_up(iface)) {
            LOG_INF("Bringing up network interface");
            int ret = net_if_up(iface);
            if ((ret < 0) && (ret != -EALREADY)) {
                LOG_ERR("Failed to bring up network interface: %d", ret);
                return;
            }
        }
        if (BIP_Address.s_addr != 0) {
            net_if_ipv4_addr_add(iface, &BIP_Address, NET_ADDR_MANUAL, 0);
            LOG_INF(
                "static IPv4 address: %s",
                net_addr_ntop(
                    AF_INET, &BIP_Address, hr_addr, NET_IPV4_ADDR_LEN));

            if (BIP_Netmask_Configured) {
                net_if_ipv4_set_netmask_by_addr(
                    iface, &BIP_Address, &BIP_Netmask);
            } else {
                BIP_Netmask =
                    net_if_ipv4_get_netmask_by_addr(iface, &BIP_Address);
            }
            bip_update_derived_broadcast();
            BIP_Interface_Configured = true;
            if (BIP_Netmask.s_addr != 0) {
                LOG_INF(
                    "static IPv4 netmask: %s",
                    net_addr_ntop(
                        AF_INET, &BIP_Netmask, hr_addr, NET_IPV4_ADDR_LEN));
            }
            return;
        }
#if defined(CONFIG_BACDL_BIP_ADDRESS_INDEX)
        if (CONFIG_BACDL_BIP_ADDRESS_INDEX >= NET_IF_MAX_IPV4_ADDR) {
            LOG_ERR(
                "%s:%d - IPv4 address index of %d is out of range (0-%d)",
                THIS_FILE, __LINE__, CONFIG_BACDL_BIP_ADDRESS_INDEX,
                NET_IF_MAX_IPV4_ADDR - 1);
            return;
        }
#endif
        LOG_INF("Obtaining IP address");
        index = wait_for_ipv4_address(iface);
        LOG_INF("Using IPv4 address at index %d", index);
        /* Build the broadcast address from the unicast and netmask */
        struct net_if_addr_ipv4 *if_addr =
            &iface->config.ip.ipv4->unicast[index];
        for (x = 0; x < IP_ADDRESS_MAX; x++) {
            unicast.address[x] = if_addr->ipv4.address.in_addr.s4_addr[x];
            broadcast.address[x] = if_addr->ipv4.address.in_addr.s4_addr[x] |
                ~if_addr->netmask.s4_addr[x];
        }
        bip_set_addr(&unicast);
        BIP_Netmask = if_addr->netmask;
        bip_update_derived_broadcast();
        BIP_Interface_Configured = true;
        LOG_INF(
            "BACnet/IP Unicast: %u.%u.%u.%u:%d", unicast.address[0],
            unicast.address[1], unicast.address[2], unicast.address[3],
            unicast.port);
        LOG_INF(
            "BACnet/IP Broadcast: %u.%u.%u.%u", broadcast.address[0],
            broadcast.address[1], broadcast.address[2], broadcast.address[3]);
    } else {
        LOG_ERR("%s:%d - Failed to set iface", THIS_FILE, __LINE__);
    }
}

static int createSocket(struct sockaddr_in *sin)
{
    int sock_fd = -1;
    const int sockopt = 1;
    int status = -1;

    /* assumes that the driver has already been initialized */
    sock_fd = zsock_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_fd < 0) {
        LOG_ERR("%s:%d - Failed to create socket", THIS_FILE, __LINE__);
        return sock_fd;
    } else {
        LOG_DBG("Socket created");
    }

    /* Allow us to use the same socket for sending and receiving */
    /* This makes sure that the src port is correct when sending */
    status = zsock_setsockopt(
        sock_fd, SOL_SOCKET, SO_REUSEADDR, &sockopt, sizeof(sockopt));
    if (status < 0) {
        zsock_close(sock_fd);
        return status;
    }

    /* bind the socket to the local port number and IP address */
    status = zsock_bind(
        sock_fd, (const struct sockaddr *)sin, sizeof(struct sockaddr));
    if (status < 0) {
        zsock_close(sock_fd);
        LOG_ERR("%s:%d - zsock_bind() failure", THIS_FILE, __LINE__);
        return status;
    } else {
        LOG_DBG("Socket bound");
    }

    return sock_fd;
}

/** Initialize the BACnet/IP services at the given interface.
 * @ingroup DLBIP
 * -# Gets the local IP address and local broadcast address from the system,
 *  and saves it into the BACnet/IP data structures.
 * -# Opens a UDP socket
 * -# Configures the socket for sending and receiving
 * -# Configures the socket so it can send broadcasts
 * -# Binds the socket to the local IP address at the specified port for
 *    BACnet/IP (by default, 0xBAC0 = 47808).
 *
 * @note For Zephyr, ifname is the index number of the interface as a string.
 *
 * @param ifname [in] The named interface to use for the network layer.
 *        If NULL, the default interface is assigned.
 * @return True if the socket is successfully opened for BACnet/IP,
 *        else False if the socket functions fail.
 */
bool bip_init(const char *ifname)
{
    int sock_fd;
    struct sockaddr_in sin = { 0 };

    /* Only call bip_set_interface() if the address has not been applied to
     * the interface yet. On re-init after bip_cleanup() (port change /
     * enable-disable cycle) the address is already applied, so calling
     * bip_set_interface() again would try to re-add a MANUAL address
     * on top of the DHCP one and corrupt the interface netmask. */
    if (!BIP_Interface_Configured) {
        bip_set_interface(ifname);
    }

    if (BIP_Address.s_addr == 0) {
        LOG_ERR(
            "%s:%d - Failed to get an IP address on interface: %s\n", THIS_FILE,
            __LINE__, ifname ? ifname : "[default]");
        return false;
    }

    /* bind the socket to the local port number and IP address */
    sin.sin_family = AF_INET;
    sin.sin_port = BIP_Port;

    sin.sin_addr.s_addr = BIP_Address.s_addr;
    sock_fd = createSocket(&sin);
    BIP_Socket = sock_fd;
    if (sock_fd < 0) {
        return false;
    }

    sin.sin_addr.s_addr = htonl(INADDR_ANY);
    sock_fd = createSocket(&sin);
    BIP_Broadcast_Socket = sock_fd;
    if (sock_fd < 0) {
        return false;
    }

    bvlc_init();

    LOG_DBG("bip_init() success");
    return true;
}

/**
 * @brief Determine if this BACnet/IP datalink is valid
 * @return true if the BACnet/IP datalink is valid
 */
bool bip_valid(void)
{
    return (BIP_Socket != -1);
}

/** Cleanup and close out the BACnet/IP services by closing the socket.
 * @ingroup DLBIP
 */
void bip_cleanup(void)
{
    LOG_DBG("bip_cleanup()");

    /* Only close the sockets — preserve BIP_Address, BIP_Broadcast_Addr, and
     * BIP_Netmask so that a subsequent bip_init() does not need to
     * configure the interface or wait for an address again. */
    if (BIP_Socket != -1) {
        zsock_close(BIP_Socket);
    }
    BIP_Socket = -1;

    if (BIP_Broadcast_Socket != -1) {
        zsock_close(BIP_Broadcast_Socket);
    }
    BIP_Broadcast_Socket = -1;

    return;
}

#if defined(CONFIG_BACDL_BIP_TEST_HOOKS)
/**
 * @brief Reset all datalink state to the power-up defaults, for unit tests
 */
void bip_test_reset(void)
{
    bip_cleanup();
    memset(&BIP_Address, 0, sizeof(BIP_Address));
    memset(&BIP_Broadcast_Addr, 0, sizeof(BIP_Broadcast_Addr));
    memset(&BIP_Netmask, 0, sizeof(BIP_Netmask));
    BIP_Netmask_Configured = false;
    BIP_Broadcast_Configured = false;
    BIP_Interface_Configured = false;
    BIP_Port = htons(CONFIG_BACDL_BIP_PORT);
}
#endif
