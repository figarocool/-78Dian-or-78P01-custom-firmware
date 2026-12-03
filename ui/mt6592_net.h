/*
 * mt6592_net.h - Native Linux 6.18 IPv4 + IPv6 + DHCP + Static Network Manager
 * Supports wlan0 (Wi-Fi) and usb0 (USB Ethernet Gadget ECM/RNDIS) with real kernel ioctls.
 */
#ifndef MT6592_NET_H
#define MT6592_NET_H

#define AF_INET          2
#define AF_INET6         10
#define SOCK_DGRAM       2
#define SOL_SOCKET       1
#define SO_BROADCAST     6
#define SO_RCVTIMEO      20
#define SIOCSIFFLAGS     0x8914
#define SIOCGIFFLAGS     0x8913
#define SIOCSIFADDR      0x8916
#define SIOCGIFADDR      0x8915
#define SIOCSIFNETMASK   0x891C
#define SIOCGIFHWADDR    0x8927
#define SIOCGIFINDEX     0x8933
#define SIOCADDRT        0x890B
#define IFF_UP           0x1
#define IFF_RUNNING      0x40

/* Network settings (synced live between PSP XMB and PSP Phone!) */
static int net_mode = 0;         /* 0 = DHCP, 1 = STATICO (NORMALE) */
static int net_ip_ver = 2;       /* 0 = SOLO IPV4, 1 = SOLO IPV6, 2 = IPV4 + IPV6 */
static int net_static_preset = 0;/* 0 = 192.168.7.2, 1 = 192.168.1.50, 2 = 10.0.0.50 */
static int net_usb_eth_on = 0;
static char net_iface[16] = "usb0";
static char net_status[48] = "PRONTO (APPLICA PER CONNETTERE)";
static char net_ipv4_str[24] = "0.0.0.0";
static char net_ipv6_str[36] = "FD00:7801::2/64";

struct net_sockaddr_in {
    uint16_t family;
    uint16_t port;
    uint32_t addr;
    uint8_t  zero[8];
};

struct net_ifreq {
    char name[16];
    union {
        struct net_sockaddr_in addr;
        uint16_t flags;
        int ifindex;
        uint8_t raw[24];
    } u;
};

struct net_in6_ifreq {
    uint8_t addr[16];
    uint32_t prefixlen;
    int ifindex;
};

struct net_rtentry {
    unsigned long pad1;
    struct net_sockaddr_in dst;
    struct net_sockaddr_in gw;
    struct net_sockaddr_in mask;
    uint16_t flags;
    int16_t pad2;
    unsigned long pad3;
    void *pad4;
    int16_t metric;
    char *dev;
    unsigned long mtu, window;
    uint16_t irtt;
};

static inline uint16_t net_htons(uint16_t x) { return (uint16_t)((x >> 8) | (x << 8)); }
static inline uint32_t net_htonl(uint32_t x) {
    return ((x & 0xFFu) << 24) | ((x & 0xFF00u) << 8) | ((x & 0xFF0000u) >> 8) | ((x >> 24) & 0xFFu);
}

static void net_ip4_to_str(uint32_t ip_be, char *out) {
    uint8_t *b = (uint8_t *)&ip_be;
    int p = 0;
    for (int i = 0; i < 4; i++) {
        int v = b[i];
        if (v >= 100) out[p++] = (char)('0' + v / 100);
        if (v >= 10)  out[p++] = (char)('0' + (v / 10) % 10);
        out[p++] = (char)('0' + v % 10);
        if (i < 3) out[p++] = '.';
    }
    out[p] = 0;
}

static void net_str_cpy(char *d, const char *s, int maxn) {
    int i = 0;
    while (i < maxn - 1 && s[i]) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static void net_write_file(const char *path, const char *s) {
    int fd = (int)sc3(5, (long)path, 1 | 64 | 512, 0644);
    if (fd >= 0) {
        int n = 0; while (s[n]) n++;
        sc3(4, fd, (long)s, n);
        sc1(6, fd);
    }
}

/* Bring up USB Ethernet Gadget (usb0 CDC-ECM) via configfs so PC/Linux/Mac sees a real NIC */
static void net_enable_usb_eth(void) {
    /* The composite gadget (serial shell + disks) owns the UDC from boot;
     * configfs refuses new functions on a bound gadget, so no USB Ethernet. */
    if (net_usb_eth_on || diag_active || usb_gadget_bound) return;
    sc5(21, (long)"configfs", (long)"/sys/kernel/config", (long)"configfs", 0, 0);
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1", 0755, 0);
    net_write_file("/sys/kernel/config/usb_gadget/g1/idVendor",  "0x054c");
    net_write_file("/sys/kernel/config/usb_gadget/g1/idProduct", "0x01c9");
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1/functions/ecm.usb0", 0755, 0);
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1/configs/c.1", 0755, 0);
    sc3(83, (long)"/sys/kernel/config/usb_gadget/g1/functions/ecm.usb0",
            (long)"/sys/kernel/config/usb_gadget/g1/configs/c.1/ecm.usb0", 0);
    { char udc[64]; find_first_udc(udc, sizeof(udc)); if (udc[0]) net_write_file("/sys/kernel/config/usb_gadget/g1/UDC", udc); }
    sleep_ms(120);
    net_usb_eth_on = 1;
}

static int net_iface_exists(const char *ifname) {
    int s = (int)sc3(281, AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    struct net_ifreq ifr;
    for (int i = 0; i < (int)sizeof(ifr); i++) ((uint8_t *)&ifr)[i] = 0;
    net_str_cpy(ifr.name, ifname, 16);
    int r = (int)sc3(54, s, SIOCGIFINDEX, (long)&ifr);
    sc1(6, s);
    return (r == 0) ? ifr.u.ifindex : 0;
}

static int net_set_ipv4(const char *ifname, uint32_t ip_be, uint32_t mask_be, uint32_t gw_be) {
    int s = (int)sc3(281, AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return -1;
    struct net_ifreq ifr;
    for (int i = 0; i < (int)sizeof(ifr); i++) ((uint8_t *)&ifr)[i] = 0;
    net_str_cpy(ifr.name, ifname, 16);
    ifr.u.flags = IFF_UP | IFF_RUNNING;
    sc3(54, s, SIOCSIFFLAGS, (long)&ifr);

    for (int i = 0; i < (int)sizeof(ifr); i++) ((uint8_t *)&ifr)[i] = 0;
    net_str_cpy(ifr.name, ifname, 16);
    ifr.u.addr.family = AF_INET;
    ifr.u.addr.addr = ip_be;
    int r = (int)sc3(54, s, SIOCSIFADDR, (long)&ifr);

    ifr.u.addr.addr = mask_be;
    sc3(54, s, SIOCSIFNETMASK, (long)&ifr);

    if (gw_be != 0) {
        struct net_rtentry rt;
        for (int i = 0; i < (int)sizeof(rt); i++) ((uint8_t *)&rt)[i] = 0;
        rt.dst.family = AF_INET;
        rt.mask.family = AF_INET;
        rt.gw.family = AF_INET;
        rt.gw.addr = gw_be;
        rt.flags = 0x0003; /* RTF_UP | RTF_GATEWAY */
        sc3(54, s, SIOCADDRT, (long)&rt);
    }
    sc1(6, s);
    if (r == 0) net_ip4_to_str(ip_be, net_ipv4_str);
    return r;
}

/* Minimal real RFC 2131 DHCPv4 client (DISCOVER -> OFFER -> assign) over UDP 68->67 */
static int net_run_dhcpv4(const char *ifname) {
    int s = (int)sc3(281, AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return -1;

    /* Bring interface UP first */
    struct net_ifreq ifr;
    for (int i = 0; i < (int)sizeof(ifr); i++) ((uint8_t *)&ifr)[i] = 0;
    net_str_cpy(ifr.name, ifname, 16);
    ifr.u.flags = IFF_UP | IFF_RUNNING;
    sc3(54, s, SIOCSIFFLAGS, (long)&ifr);

    uint8_t mac[6] = {0x02, 0x78, 0x01, 0x00, 0x00, 0x01};
    if (sc3(54, s, SIOCGIFHWADDR, (long)&ifr) == 0) {
        for (int i = 0; i < 6; i++) mac[i] = ifr.u.raw[2 + i];
    }

    int one = 1;
    sc5(294, s, SOL_SOCKET, SO_BROADCAST, (long)&one, sizeof(one));
    long tv[2] = { 1, 500000 }; /* 1.5s timeout */
    sc5(294, s, SOL_SOCKET, SO_RCVTIMEO, (long)tv, sizeof(tv));

    struct net_sockaddr_in loc;
    for (int i = 0; i < (int)sizeof(loc); i++) ((uint8_t *)&loc)[i] = 0;
    loc.family = AF_INET;
    loc.port = net_htons(68);
    sc3(282, s, (long)&loc, sizeof(loc));

    /* Build DHCPDISCOVER packet (300 bytes) */
    uint8_t pkt[300];
    for (int i = 0; i < 300; i++) pkt[i] = 0;
    pkt[0] = 1; pkt[1] = 1; pkt[2] = 6; /* BOOTREQUEST, Ethernet, hlen=6 */
    pkt[4] = 0x78; pkt[5] = 0x01; pkt[6] = 0xCA; pkt[7] = 0xFE; /* XID */
    pkt[10] = 0x80; /* Broadcast flag */
    for (int i = 0; i < 6; i++) pkt[28 + i] = mac[i];
    pkt[236] = 99; pkt[237] = 130; pkt[238] = 83; pkt[239] = 99; /* DHCP magic */
    pkt[240] = 53; pkt[241] = 1; pkt[242] = 1; /* Option 53: DISCOVER */
    pkt[243] = 55; pkt[244] = 2; pkt[245] = 1; pkt[246] = 3; /* Req: mask, router */
    pkt[247] = 255;

    struct net_sockaddr_in dst;
    for (int i = 0; i < (int)sizeof(dst); i++) ((uint8_t *)&dst)[i] = 0;
    dst.family = AF_INET;
    dst.port = net_htons(67);
    dst.addr = 0xFFFFFFFFu;
    sc6(290, s, (long)pkt, 300, 0, (long)&dst, sizeof(dst));

    uint8_t rx[548];
    long n = sc6(292, s, (long)rx, sizeof(rx), 0, 0, 0);
    sc1(6, s);

    if (n >= 240 && rx[0] == 2 && rx[4] == 0x78 && rx[5] == 0x01) {
        uint32_t yiaddr = *(uint32_t *)(rx + 16);
        uint32_t mask = net_htonl(0xFFFFFF00u), gw = 0;
        int i = 240;
        while (i + 2 < n && rx[i] != 255) {
            uint8_t opt = rx[i], len = rx[i + 1];
            if (opt == 1 && len == 4) mask = *(uint32_t *)(rx + i + 2);
            if (opt == 3 && len >= 4) gw   = *(uint32_t *)(rx + i + 2);
            i += 2 + len;
        }
        if (yiaddr != 0) {
            net_set_ipv4(ifname, yiaddr, mask, gw);
            return 0;
        }
    }
    return -1;
}

static void net_apply_ipv6(const char *ifname, int enable) {
    /* Toggle IPv6 SLAAC + configure static ULA fd00:7801::2/64 when enabled */
    char p[80];
    net_str_cpy(p, "/proc/sys/net/ipv6/conf/", 80);
    int k = 24;
    for (int i = 0; ifname[i] && k < 60; i++) p[k++] = ifname[i];
    const char *suf = "/disable_ipv6";
    for (int i = 0; suf[i] && k < 79; i++) p[k++] = suf[i];
    p[k] = 0;
    net_write_file(p, enable ? "0" : "1");

    if (!enable) { net_str_cpy(net_ipv6_str, "DISATTIVO", 36); return; }
    int idx = net_iface_exists(ifname);
    if (idx <= 0) return;
    int s6 = (int)sc3(281, AF_INET6, SOCK_DGRAM, 0);
    if (s6 >= 0) {
        struct net_in6_ifreq ifr6;
        for (int i = 0; i < (int)sizeof(ifr6); i++) ((uint8_t *)&ifr6)[i] = 0;
        ifr6.addr[0] = 0xFD; ifr6.addr[1] = 0x00; ifr6.addr[2] = 0x78; ifr6.addr[3] = 0x01;
        ifr6.addr[15] = 0x02;
        ifr6.prefixlen = 64;
        ifr6.ifindex = idx;
        sc3(54, s6, SIOCSIFADDR, (long)&ifr6);
        sc1(6, s6);
        net_str_cpy(net_ipv6_str, "FD00:7801::2/64 + SLAAC", 36);
    }
}

static void net_apply_settings(void) {
    /* Prefer wlan0 if a Wi-Fi device is present, otherwise bring up usb0 (ECM) */
    if (net_iface_exists("wlan0") > 0) {
        net_str_cpy(net_iface, "wlan0", 16);
    } else {
        net_enable_usb_eth();
        if (net_iface_exists("usb0") > 0) net_str_cpy(net_iface, "usb0", 16);
        else net_str_cpy(net_iface, "lo", 16);
    }

    int want_v4 = (net_ip_ver == 0 || net_ip_ver == 2);
    int want_v6 = (net_ip_ver == 1 || net_ip_ver == 2);
    net_apply_ipv6(net_iface, want_v6);

    if (want_v4) {
        if (net_mode == 0) {
            if (net_run_dhcpv4(net_iface) == 0) {
                net_str_cpy(net_status, "CONNESSO (DHCP OK!)", 48);
            } else {
                /* Fallback IP so link is immediately usable even without DHCP server */
                net_set_ipv4(net_iface, net_htonl(0xC0A80702u), net_htonl(0xFFFFFF00u), net_htonl(0xC0A80701u));
                net_str_cpy(net_status, "NO SERVER DHCP -> 192.168.7.2", 48);
            }
        } else {
            static const uint32_t ips[3] = { 0xC0A80702u, 0xC0A80132u, 0x0A000032u };
            static const uint32_t gws[3] = { 0xC0A80701u, 0xC0A80101u, 0x0A000001u };
            int p = net_static_preset % 3;
            net_set_ipv4(net_iface, net_htonl(ips[p]), net_htonl(0xFFFFFF00u), net_htonl(gws[p]));
            net_str_cpy(net_status, "CONNESSO (IP STATICO OK!)", 48);
        }
    } else {
        net_str_cpy(net_ipv4_str, "DISATTIVO", 24);
        net_str_cpy(net_status, "SOLO IPV6 ATTIVO!", 48);
    }
}

#endif
