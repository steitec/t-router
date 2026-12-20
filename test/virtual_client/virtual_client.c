#include "virtual_client.h"

#include <esp_attr.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_netif_net_stack.h>
#include <esp_timer.h>
#include <esp_private/wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dhcp_reservations.h"
#include "portmap.h"
#include "router.h"
#include "settings.h"
#include "vpn.h"

uint32_t hooks_dropped(void);
static uint8_t mac[6] = {0x02, 0x54, 0x52, 0x00, 0x00, 0x01};
static struct netif *ap;
static netif_linkoutput_fn real_output;
static uint32_t my_ip, router_ip, dns_ip;  // network byte order
static SemaphoreHandle_t answer;
static uint8_t last[1600];  // last frame a command waits for
static int last_len;
static volatile int want_port;  // UDP port we wait on, -1 = ICMP echo reply

static void put16(uint8_t *p, uint16_t v) { p[0] = v >> 8; p[1] = (uint8_t)v; }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t sum(const uint8_t *p, int n, uint32_t s) {
    for (int i = 0; i < n; i += 2) s += (uint32_t)(p[i] << 8 | (i + 1 < n ? p[i + 1] : 0));
    return s;
}
static uint16_t fold(uint32_t s) {
    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return (uint16_t)~s;
}

typedef struct { const uint8_t *data; int len; } frame_t;
static esp_err_t inject_lwip(void *ctx) {
    const frame_t *f = ctx;
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)f->len, PBUF_RAM);
    if (!p) return ESP_ERR_NO_MEM;
    pbuf_take(p, f->data, (u16_t)f->len);
    if (ap->input(p, ap) != ERR_OK) pbuf_free(p);
    return ESP_OK;
}
static void inject(const uint8_t *data, int len) {
    frame_t f = {data, len};
    esp_netif_tcpip_exec(inject_lwip, &f);
}

// Builds Ethernet + IPv4 around a payload that is already at f + 34
static void send_ip(uint8_t *f, uint32_t src, uint32_t dst, uint8_t proto, int payload) {
    if (dst == 0xFFFFFFFF) memset(f, 0xFF, 6);
    else memcpy(f, ap->hwaddr, 6);
    memcpy(f + 6, mac, 6);
    put16(f + 12, 0x0800);
    uint8_t *ip = f + 14;
    memset(ip, 0, 20);
    ip[0] = 0x45;
    put16(ip + 2, (uint16_t)(20 + payload));
    static uint16_t id;
    put16(ip + 4, ++id);
    ip[8] = 64;
    ip[9] = proto;
    memcpy(ip + 12, &src, 4);
    memcpy(ip + 16, &dst, 4);
    put16(ip + 10, fold(sum(ip, 20, 0)));
    uint8_t *d = ip + 20;
    if (proto == 6 || proto == 17) {
        const int at = proto == 6 ? 16 : 6;
        put16(d + at, 0);
        put16(d + at, fold(sum(d, payload, sum(ip + 12, 8, proto + payload))));
    }
    inject(f, 34 + payload);
}
static void send_udp(uint8_t *f, uint32_t src, uint32_t dst, int sport, int dport, int len) {
    put16(f + 34, (uint16_t)sport);
    put16(f + 36, (uint16_t)dport);
    put16(f + 38, (uint16_t)(8 + len));
    send_ip(f, src, dst, 17, 8 + len);
}

static bool checksum_ok(const uint8_t *ip, int payload) {
    const uint8_t *d = ip + 20;
    if (fold(sum(ip, 20, 0))) return false;
    if (ip[9] == 1) return !fold(sum(d, payload, 0));
    if (ip[9] == 17 && !get16(d + 6)) return true;
    return !fold(sum(d, payload, sum(ip + 12, 8, ip[9] + payload)));
}

// frames from the router to us, in our own task
static void receive(const uint8_t *f, int len) {
    static uint8_t out[1600];
    if (get16(f + 12) == 0x0806 && len >= 42 && get16(f + 20) == 1 && my_ip && !memcmp(f + 38, &my_ip, 4)) {
        memcpy(out, f, 42);  // ARP: who has our address?
        memcpy(out, f + 6, 6);
        memcpy(out + 6, mac, 6);
        put16(out + 20, 2);
        memcpy(out + 22, mac, 6);
        memcpy(out + 28, &my_ip, 4);
        memcpy(out + 32, f + 22, 10);
        inject(out, 42);
        return;
    }
    if (get16(f + 12) != 0x0800 || len < 42) return;
    const uint8_t *ip = f + 14, *d = ip + 20;
    const int payload = get16(ip + 2) - 20;
    uint32_t src;
    memcpy(&src, ip + 12, 4);
    if (payload < 8 || 34 + payload > len) return;
    if (!checksum_ok(ip, payload)) {
        printf("vc: bad checksum, protocol %d\n", ip[9]);
        return;
    }
    if ((ip[9] == 17 && want_port == get16(d + 2)) || (ip[9] == 1 && want_port == -1 && d[0] == 0)) {
        memcpy(last, f, len);
        last_len = len;
        want_port = 0;
        xSemaphoreGive(answer);
    } else if (ip[9] == 17 && my_ip) {  // echo
        memcpy(out + 42, d + 8, payload - 8);
        send_udp(out, my_ip, src, get16(d + 2), get16(d), payload - 8);
    } else if (ip[9] == 6 && (d[13] & 0x03)) {  // SYN or FIN: accept / confirm
        uint8_t *t = out + 34;
        memcpy(t, d + 2, 2);
        memcpy(t + 2, d, 2);
        const uint32_t seq = htonl(1000 + (d[13] & 1)), ack = htonl(ntohl(*(const uint32_t *)(d + 4)) + 1);
        memcpy(t + 4, &seq, 4);
        memcpy(t + 8, &ack, 4);
        t[12] = 0x50;
        t[13] = d[13] & 2 ? 0x12 : 0x11;
        put16(t + 14, 4096);
        put16(t + 18, 0);
        send_ip(out, my_ip, src, 6, 20);
    }
}

static QueueHandle_t frames;
static void task(void *arg) {
    for (;;) {
        struct pbuf *p;
        if (!xQueueReceive(frames, &p, portMAX_DELAY)) continue;
        receive(p->payload, p->tot_len);
        pbuf_free(p);
    }
}

static err_t output(struct netif *n, struct pbuf *p) {
    const uint8_t *to = p->payload;
    const bool us = !memcmp(to, mac, 6);
    if (us || (to[0] & 1)) {
        struct pbuf *c = pbuf_clone(PBUF_RAW, PBUF_RAM, p);
        if (c && !xQueueSend(frames, &c, 0)) pbuf_free(c);
    }
    return us ? ERR_OK : real_output(n, p);
}

static esp_err_t install(void *ctx) {
    ap = esp_netif_get_netif_impl(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"));
    if (ap->linkoutput != output) {
        real_output = ap->linkoutput;
        ap->linkoutput = output;
    }
    router_ip = netif_ip4_addr(ap)->addr;
    return ESP_OK;
}

// --- leak test: what really leaves on the uplink's radio ---
static volatile bool cut, flowing;
static volatile uint32_t watch_ip, leaks, dns_leaks, encrypted, sent;

static uint32_t frames_out;
static char dhcp_seen[100] = "none";
static bool contains(const uint8_t *p, int n, const char *text) {
    const int k = (int)strlen(text);
    for (int i = 0; i + k <= n; i++)
        if (!memcmp(p + i, text, k)) return true;
    return false;
}

// Returns false if the frame must not go out. Called for every frame of the uplink, right before the radio.
static bool uplink_frame(const uint8_t *c, int len) {
    frames_out++;
    if (len >= 42 && get16(c + 12) == 0x0800) {
        uint32_t dst;
        memcpy(&dst, c + 30, 4);
        const int port = c[23] == 17 ? get16(c + 36) : 0;
        if (port == 67) {  // what t-router tells the uplink about itself; first 3 bytes of the address only
            char o12[33] = "-";
            bool vendor = false;
            for (int i = 42 + 240; i + 2 < len && c[i] != 255; i += c[i] ? c[i + 1] + 2 : 1) {
                if (c[i] == 12) snprintf(o12, sizeof(o12), "%.*s", c[i + 1], (const char *)c + i + 2);
                vendor |= c[i] == 60;
            }
            snprintf(dhcp_seen, sizeof(dhcp_seen), "from=%02x:%02x:%02x same_in_dhcp=%d name=%s vendor=%d", c[6], c[7], c[8],
                     !memcmp(c + 6, c + 42 + 28, 6), o12, vendor);
        }
        if (dst == watch_ip && (c[23] == 1 || port == 53)) leaks++;
        if (contains(c + 42, len - 42, "leaktest")) dns_leaks++;
        if (port == 2408 || port == 500 || port == 1701 || port == 4500 || port == 51820) {
            encrypted++;
            if (cut) return false;
        }
    }
    return true;
}

// Wrapped by the linker: the last functions before the WiFi driver. netif hooks would get lost whenever
// ESP-IDF creates the interface again.
int __real_esp_wifi_internal_tx(wifi_interface_t ifx, void *buffer, uint16_t len);
int __wrap_esp_wifi_internal_tx(wifi_interface_t ifx, void *buffer, uint16_t len) {
    if (ifx == WIFI_IF_STA && !uplink_frame(buffer, len)) return 0;
    return __real_esp_wifi_internal_tx(ifx, buffer, len);
}
esp_err_t __real_esp_wifi_internal_tx_by_ref(wifi_interface_t ifx, void *buffer, size_t len, void *ref);
esp_err_t __wrap_esp_wifi_internal_tx_by_ref(wifi_interface_t ifx, void *buffer, size_t len, void *ref) {
    if (ifx == WIFI_IF_STA && !uplink_frame(buffer, (int)len)) return ESP_OK;
    return __real_esp_wifi_internal_tx_by_ref(ifx, buffer, len, ref);
}

static char portal[16];
static uint16_t portal_port;
int __real_probe_uplink(const char *host, uint16_t port);
int __wrap_probe_uplink(const char *host, uint16_t port) {  // a PC plays the login page
    return portal[0] ? __real_probe_uplink(portal, portal_port) : __real_probe_uplink(host, port);
}

// Wrapped by the linker: the netif's own input function belongs to netif_hooks.c
int __real_trouter_ip4_input(struct pbuf *p, struct netif *inp);
int __wrap_trouter_ip4_input(struct pbuf *p, struct netif *inp) {
    uint8_t c[24];
    if (cut && pbuf_copy_partial(p, c, sizeof(c), 0) == sizeof(c) && c[9] == 17) {
        const int from = get16(c + 20);
        if (from == 2408 || from == 500 || from == 1701 || from == 4500 || from == 51820) {
            pbuf_free(p);
            return 1;
        }
    }
    return __real_trouter_ip4_input(p, inp);
}

// A device that never stops: ping and direct DNS to watch_ip, DNS question to the router, all the time
static void flow(void *arg) {
    static uint8_t f[400];
    static const uint8_t q[] = {0x55, 0x55, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 8, 'l', 'e', 'a', 'k', 't', 'e', 's', 't',
                                7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 0, 0, 1, 0, 1};
    while (flowing) {
        uint8_t *e = f + 34;
        memset(e, 0, 40);
        e[0] = 8;
        put16(e + 4, 0x4C4B);
        put16(e + 2, fold(sum(e, 40, 0)));
        send_ip(f, my_ip, watch_ip, 1, 40);
        memcpy(f + 42, q, sizeof(q));
        send_udp(f, my_ip, watch_ip, 5400, 53, sizeof(q));
        memcpy(f + 42, q, sizeof(q));
        send_udp(f, my_ip, dns_ip, 5401, 53, sizeof(q));
        sent += 3;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    vTaskDelete(NULL);
}

static bool wait_answer(void) { return xSemaphoreTake(answer, pdMS_TO_TICKS(3000)); }

static bool dhcp_step(uint8_t *f, uint8_t type, uint32_t wish, uint32_t server) {
    uint8_t *b = f + 42;
    memset(b, 0, 300);
    b[0] = 1;
    b[1] = 1;
    b[2] = 6;
    b[4] = 0x77;
    memcpy(b + 28, mac, 6);
    const uint8_t head[] = {99, 130, 83, 99, 53, 1, type, 12, 7, 'v', 'i', 'r', 't', 'u', 'a', 'l', 55, 3, 1, 3, 6};
    memcpy(b + 236, head, sizeof(head));
    uint8_t *o = b + 236 + sizeof(head);
    if (wish) {
        *o++ = 50; *o++ = 4; memcpy(o, &wish, 4); o += 4;
        *o++ = 54; *o++ = 4; memcpy(o, &server, 4); o += 4;
    }
    *o = 255;
    want_port = 68;
    send_udp(f, 0, 0xFFFFFFFF, 68, 67, 300);
    return wait_answer();
}
static const uint8_t *option(uint8_t code) {
    for (const uint8_t *o = last + 42 + 240; o < last + last_len && *o != 255; o += *o ? o[1] + 2 : 1)
        if (*o == code) return o + 2;
    return NULL;
}

static RTC_NOINIT_ATTR uint32_t boot_magic;
static RTC_NOINIT_ATTR char boot_ip[16];

void virtual_client_command(const char *args) {
    static uint8_t f[1600];
    if (!answer) {
        answer = xSemaphoreCreateBinary();
        frames = xQueueCreate(32, sizeof(struct pbuf *));
        xTaskCreatePinnedToCore(task, "vclient", 6144, NULL, 8, NULL, 0);
    }
    xSemaphoreTake(answer, 0);
    esp_netif_tcpip_exec(install, NULL);
    char cmd[12] = "", a[80] = "", b[12] = "", c[12] = "";
    sscanf(args, "%11s %79s %11s %11s", cmd, a, b, c);
    static char conf[1000];
    if (!strncmp(args, "conf ", 5)) {  // a WireGuard file line by line, as from the SD card
        strlcat(conf, args + 5, sizeof(conf));
        strlcat(conf, "\n", sizeof(conf));
        puts("vc conf: ok");
        return;
    }
    char s[3][16];
    if (!strcmp(cmd, "mac")) {  // another device
        mac[5] = (uint8_t)atoi(a);
        my_ip = 0;
        printf("vc mac: %d\n", mac[5]);
    } else if (!strcmp(cmd, "dhcp")) {
        my_ip = 0;
        uint32_t ip, server;
        const uint8_t *o;
        if (!dhcp_step(f, 1, 0, 0) || !(o = option(54))) { puts("vc dhcp: no offer"); return; }
        memcpy(&ip, last + 42 + 16, 4);
        memcpy(&server, o, 4);
        if (!dhcp_step(f, 3, ip, server) || !(o = option(53)) || *o != 5) { puts("vc dhcp: no ack"); return; }
        memcpy(&my_ip, last + 42 + 16, 4);
        dns_ip = 0;
        if ((o = option(6))) memcpy(&dns_ip, o, 4);
        uint32_t gw = 0;
        if ((o = option(3))) memcpy(&gw, o, 4);
        inet_ntop(AF_INET, &my_ip, s[0], 16);
        inet_ntop(AF_INET, &gw, s[1], 16);
        inet_ntop(AF_INET, &dns_ip, s[2], 16);
        printf("vc dhcp: ip=%s router=%s dns=%s\n", s[0], s[1], s[2]);
    } else if (!strcmp(cmd, "dns")) {
        uint8_t *q = f + 42;
        const uint8_t head[12] = {0x12, 0x34, 1, 0, 0, 1};
        memcpy(q, head, 12);
        int n = 12;
        for (char *save, *part = strtok_r(a, ".", &save); part; part = strtok_r(NULL, ".", &save)) {
            q[n++] = (uint8_t)strlen(part);
            memcpy(q + n, part, strlen(part));
            n += (int)strlen(part);
        }
        const uint8_t tail[5] = {0, 0, 1, 0, 1};
        memcpy(q + n, tail, 5);
        want_port = 5353;
        send_udp(f, my_ip, dns_ip, 5353, 53, n + 5);
        if (!wait_answer()) { puts("vc dns: no answer"); return; }
        const uint8_t *r = last + 42;
        printf("vc dns: id=%s rcode=%d answers=%d\n", r[0] == 0x12 && r[1] == 0x34 ? "ok" : "bad", r[3] & 15, get16(r + 6));
    } else if (!strcmp(cmd, "ping")) {
        const uint32_t to = inet_addr(a);
        uint8_t *e = f + 34;
        memset(e, 0, 40);
        e[0] = 8;
        put16(e + 4, 0x7474);
        put16(e + 2, fold(sum(e, 40, 0)));
        const int64_t t = esp_timer_get_time();
        want_port = -1;
        send_ip(f, my_ip, to, 1, 40);
        if (!wait_answer()) { puts("vc ping: no answer"); return; }
        inet_ntop(AF_INET, last + 14 + 12, s[0], 16);
        printf("vc ping: answer from %s in %d ms\n", s[0], (int)((esp_timer_get_time() - t) / 1000));
    } else if (!strcmp(cmd, "blast")) {
        const uint32_t to = inet_addr(a);
        const int64_t end = esp_timer_get_time() + atoi(c) * 1000000LL;
        int n = 0;
        memset(f + 42, 0x55, 1400);
        while (esp_timer_get_time() < end) {
            send_udp(f, my_ip, to, 6000, atoi(b), 1400);
            if (++n % 8 == 0) vTaskDelay(1);  // at most 8 packets per ms
        }
        printf("vc blast: offered %d packets\n", n);
    } else if (!strcmp(cmd, "fix")) printf("vc fix: %d\n", add_dhcp_reservation(mac, inet_addr(a), "virtual"));
    else if (!strcmp(cmd, "unfix")) printf("vc unfix: %d\n", del_dhcp_reservation(mac));
    else if (!strcmp(cmd, "forward"))
        printf("vc forward: %d\n", add_portmap(a[0] == 'u' ? PROTO_UDP : PROTO_TCP, (uint16_t)atoi(b), my_ip, (uint16_t)atoi(c)));
    else if (!strcmp(cmd, "unforward"))
        printf("vc unforward: %d\n", del_portmap(a[0] == 'u' ? PROTO_UDP : PROTO_TCP, (uint16_t)atoi(b)));
    else if (!strcmp(cmd, "flow")) {  // flow IP | flow stop
        const bool was = flowing;
        flowing = strcmp(a, "stop") != 0;
        if (flowing) {
            watch_ip = inet_addr(a);
            leaks = dns_leaks = encrypted = sent = 0;
            if (!was) xTaskCreatePinnedToCore(flow, "flow", 4096, NULL, 5, NULL, 1);
        }
        puts("vc flow: ok");
    } else if (!strcmp(cmd, "seen")) printf("vc seen: %s frames=%u\n", dhcp_seen, (unsigned)frames_out);
    else if (!strcmp(cmd, "bootflow")) {  // restart and send from the first moment on
        boot_magic = 0x54524654;
        strlcpy(boot_ip, a, sizeof(boot_ip));
        esp_restart();
    } else if (!strcmp(cmd, "leaks"))
        printf("vc leaks: sent=%u plain=%u dns=%u encrypted=%u dropped=%u\n", (unsigned)sent, (unsigned)leaks,
               (unsigned)dns_leaks, (unsigned)encrypted, (unsigned)hooks_dropped());
    else if (!strcmp(cmd, "confend")) {
        vpn_profile_t p;
        const char *err = vp_parse_conf(conf, &p);
        printf("vc conf: %s\n", err ? err : vpn_use_file(&p) == ESP_OK ? "used" : "not stored");
        conf[0] = 0;
    } else if (!strcmp(cmd, "foreign") || !strcmp(cmd, "home")) {  // T-Boot's network as if it was a foreign one
        settings_t t;
        settings_get(&t);
        t.sta_ssid[0] = t.sta_psk[0] = 0;
        if (cmd[0] == 'f') settings_tboot_wifi(t.sta_ssid, t.sta_psk);
        settings_save(&t);
        router_apply_uplink();
        puts("vc network: ok");
    } else if (!strcmp(cmd, "portal")) {  // portal IP PORT | portal
        portal_port = (uint16_t)atoi(b);
        strlcpy(portal, a, sizeof(portal));
        puts("vc portal: ok");
    } else if (!strcmp(cmd, "cut")) {  // the uplink swallows WireGuard
        cut = a[0] == '1';
        printf("vc cut: %d\n", cut);
    } else puts("vc: unknown command");
}

static void boot_task(void *arg) {
    char c[40];
    vTaskDelay(pdMS_TO_TICKS(300));
    for (int i = 0; i < 100 && !my_ip; i++) {
        virtual_client_command("dhcp");
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    snprintf(c, sizeof(c), "flow %s", boot_ip);
    virtual_client_command(c);
    printf("vc boot: %u bytes of stack left\n", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    vTaskDelete(NULL);
}

void virtual_client_boot(void) {
    if (boot_magic != 0x54524654) return;
    boot_magic = 0;
    boot_ip[15] = 0;
    xTaskCreatePinnedToCore(boot_task, "vcboot", 4096, NULL, 5, NULL, 1);
}
