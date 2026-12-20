#include "router.h"

#include <esp_event.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <mbedtls/md.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lwip/inet.h>
#include <lwip/netif.h>
#include <esp_netif_net_stack.h>
#include <esp_netif_sntp.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dhcp_reservations.h"
#include "dns_forward.h"
#include "netif_hooks.h"
#include "portmap.h"
#include "router_logic.h"
#include "vpn_logic.h"

static const char *TAG = "router";

#define NO_IP_MS 15000       // connected, but no address after this time
#define TICK_MS 1000
#define SCAN_TIMEOUT_MS 15000

typedef enum { M_STA_CONNECTED, M_STA_LOST, M_GOT_IP, M_LOST_IP, M_AP_START, M_SCAN_DONE,
               M_UPLINK, M_AP, M_DNS, M_SCAN, M_VPN, M_LOGIN, M_TUNNEL } msg_type_t;
typedef struct {
    msg_type_t type;
    int reason;
} msg_t;

static QueueHandle_t queue;
static SemaphoreHandle_t mutex;  // status, scan results
static router_status_t status;
static router_scan_t scan_list[ROUTER_MAX_SCAN];
static int scan_len;
static esp_netif_t *sta_if, *ap_if;

// --- router task only ---
static unsigned attempt;
static int64_t retry_at, no_ip_at, scan_until;  // ms, 0 = off
static bool scan_wanted;
static int ignore_lost;  // disconnects we caused ourselves
static int64_t login_until;
static struct netif *tunnel;  // what the VPN component offers; see M_TUNNEL
static uint32_t tunnel_dns;
static uint16_t tunnel_mss;
static SemaphoreHandle_t tunnel_done;
static bool associated;  // between our esp_wifi_connect() and the next disconnect event

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }
static void lock(void) { xSemaphoreTake(mutex, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(mutex); }
static void post(msg_type_t type, int reason) {
    const msg_t m = {type, reason};
    xQueueSend(queue, &m, pdMS_TO_TICKS(200));
}

// Kill switch. Called at every change of the uplink, before anything else uses the new state.
static void update_gate(void) {
    settings_t s;
    settings_get(&s);
    lock();
    if (status.uplink != UPLINK_UP) login_until = 0;
    status.trusted = !status.open_network && settings_trusted(status.ssid);
    const vl_input_t in = {.on = s.vpn_on, .lock = s.vpn_lock, .uplink_up = status.uplink == UPLINK_UP,
                           .trusted = status.trusted, .login = login_until != 0};
    const bool only = vl_tunnel_only(&in);
    status.blocked = only && !status.tunnel;
    const uint32_t ip = status.ip, mask = status.mask;
    unlock();
    hooks_set_gate(only, htonl(ip), htonl(mask));
}

static void set_uplink(uplink_state_t s, uplink_fail_t f) {
    lock();
    status.uplink = s;
    status.fail = f;
    if (s != UPLINK_UP) {
        status.ip = status.mask = status.gw = status.dns = 0;
        status.conflict_ip = 0;
    }
    unlock();
    update_gate();
}

// --- own WiFi -------------------------------------------------------------------------------------

static void set_ap_address(uint32_t ip) {
    const esp_netif_ip_info_t info = {.ip.addr = htonl(ip), .gw.addr = htonl(ip), .netmask.addr = htonl(0xFFFFFF00)};
    esp_netif_dhcps_stop(ap_if);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_set_ip_info(ap_if, &info));
    uint8_t offer = 0x02;  // the devices ask the router (dns_forward)
    esp_netif_dhcps_option(ap_if, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof(offer));
    const esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4, .ip.u_addr.ip4.addr = htonl(ip)};
    esp_netif_set_dns_info(ap_if, ESP_NETIF_DNS_MAIN, (esp_netif_dns_info_t *)&dns);
    esp_netif_dhcps_start(ap_if);
    hooks_set_ap_ip(htonl(ip));
}

static void update_dns(void) {
    settings_t s;
    settings_get(&s);
    uint32_t server = htonl(s.dns);
    lock();
    const bool up = status.uplink == UPLINK_UP;
    const bool ap = status.ap_up, blocked = status.blocked, vpn = status.tunnel;
    unlock();
    esp_netif_dns_info_t d = {0};
    if (!server && esp_netif_get_dns_info(sta_if, ESP_NETIF_DNS_MAIN, &d) == ESP_OK) server = d.ip.u_addr.ip4.addr;
    char iface[8] = "";
    if (vpn) {
        server = htonl(tunnel_dns);
        netif_index_to_name(netif_get_index(tunnel), iface);
    } else if (blocked) server = 0;
    lock();
    status.dns = up ? ntohl(server) : 0;
    unlock();
    dns_forward_set(ap ? htonl(s.ap_ip) : 0, up ? server : 0, iface);
}

static void configure_ap(void) {
    settings_t s;
    settings_get(&s);
    // The settings always hold a valid password; never open a network without one.
    const bool on = s.ap_on && rl_valid_psk(s.ap_psk) && rl_valid_ssid(s.ap_ssid);
    lock();
    status.ap_up = false;
    strlcpy(status.ap_ssid, s.ap_ssid, sizeof(status.ap_ssid));
    status.ap_ip = s.ap_ip;
    unlock();
    if (!on) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_STA));
        update_dns();
        return;
    }
    wifi_config_t c = {0};
    c.ap.ssid_len = strlen(s.ap_ssid);
    memcpy(c.ap.ssid, s.ap_ssid, c.ap.ssid_len);
    memcpy(c.ap.password, s.ap_psk, strlen(s.ap_psk));
    c.ap.channel = 1;  // follows the uplink as soon as it is connected
    c.ap.authmode = s.ap_wpa3 ? WIFI_AUTH_WPA2_WPA3_PSK : WIFI_AUTH_WPA2_PSK;
    c.ap.ssid_hidden = s.ap_hidden;
    c.ap.max_connection = ROUTER_MAX_CLIENTS;
    c.ap.beacon_interval = 100;
    c.ap.pmf_cfg.required = false;
    uint8_t channel;
    wifi_second_chan_t second;
    if (esp_wifi_get_channel(&channel, &second) == ESP_OK && channel) c.ap.channel = channel;
    set_ap_address(s.ap_ip);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_APSTA));
    const esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &c);
    if (err != ESP_OK) ESP_LOGE(TAG, "own WiFi: %s", esp_err_to_name(err));
}

static void ap_started(void) {
    hooks_install(sta_if, ap_if);
    const esp_err_t err = esp_netif_napt_enable(ap_if);
    if (err != ESP_OK) ESP_LOGE(TAG, "NAT: %s", esp_err_to_name(err));
    lock();
    status.ap_up = true;
    const uint32_t ip = status.ip;
    unlock();
    apply_portmap_tab(htonl(ip));
    update_dns();
}

// A foreign network sees another address than all others, but always the same one, so its login stays valid.
static void set_identity(const char *ssid, bool own_network) {
    uint8_t mac[6], secret[32], hash[32];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    if (!own_network) {
        if (settings_load_blob("mac_secret", secret, sizeof(secret)) != ESP_OK) {
            esp_fill_random(secret, sizeof(secret));
            settings_save_blob("mac_secret", secret, sizeof(secret));
        }
        mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, sizeof(secret), (const uint8_t *)ssid,
                        strlen(ssid), hash);
        vl_private_mac(hash, mac);
    }
    uint8_t now[6];
    if (esp_wifi_get_mac(WIFI_IF_STA, now) != ESP_OK || memcmp(now, mac, 6)) {
        const esp_err_t err = esp_wifi_set_mac(WIFI_IF_STA, mac);
        if (err != ESP_OK) ESP_LOGE(TAG, "MAC address: %s", esp_err_to_name(err));
        else esp_netif_set_mac(sta_if, mac);
    }
    esp_netif_set_hostname(sta_if, own_network ? "t-router" : "");  // "" = DHCP sends no name
}

// --- uplink ---------------------------------------------------------------------------------------

static void connect_uplink(void) {
    settings_t s;
    settings_get(&s);
    retry_at = no_ip_at = 0;
    // Without an own choice the network from T-Boot's settings is used.
    const bool own = rl_valid_ssid(s.sta_ssid);
    if (!own) {
        s.sta_static = false;
        settings_tboot_wifi(s.sta_ssid, s.sta_psk);
    }
    lock();
    status.from_tboot = !own;
    status.open_network = !s.sta_psk[0];
    strlcpy(status.ssid, s.sta_ssid, sizeof(status.ssid));
    const uplink_fail_t last = status.fail;
    unlock();
    if (!rl_valid_ssid(s.sta_ssid)) {
        set_uplink(UPLINK_OFF, FAIL_NONE);
        return;
    }
    set_identity(s.sta_ssid, !own || (s.sta_psk[0] && settings_trusted(s.sta_ssid)));
    wifi_config_t c = {0};
    memcpy(c.sta.ssid, s.sta_ssid, strlen(s.sta_ssid));
    memcpy(c.sta.password, s.sta_psk, strlen(s.sta_psk));
    c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    c.sta.threshold.authmode = s.sta_psk[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    c.sta.pmf_cfg.capable = true;
    c.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_STA, &c));
    if (s.sta_static) {
        esp_netif_dhcpc_stop(sta_if);
        const esp_netif_ip_info_t info = {
            .ip.addr = htonl(s.sta_ip), .netmask.addr = htonl(s.sta_mask), .gw.addr = htonl(s.sta_gw)};
        esp_netif_set_ip_info(sta_if, &info);
        esp_netif_dns_info_t d = {.ip.type = ESP_IPADDR_TYPE_V4, .ip.u_addr.ip4.addr = htonl(s.dns ? s.dns : s.sta_gw)};
        esp_netif_set_dns_info(sta_if, ESP_NETIF_DNS_MAIN, &d);
    } else {
        esp_netif_dhcpc_start(sta_if);
    }
    set_uplink(UPLINK_CONNECTING, last);
    const esp_err_t err = esp_wifi_connect();
    associated = err == ESP_OK;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "connect: %s", esp_err_to_name(err));
        retry_at = now_ms() + rl_retry_delay_ms(attempt++);
        set_uplink(UPLINK_WAITING, FAIL_LOST);
    }
}

static void disconnect_uplink(void) {
    retry_at = no_ip_at = 0;
    if (associated && esp_wifi_disconnect() == ESP_OK) ignore_lost++;
    associated = false;
    apply_portmap_tab(0);
}

static uplink_fail_t fail_of(int reason) {
    switch (reason) {
        case WIFI_REASON_AUTH_EXPIRE:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_MIC_FAILURE: return FAIL_PASSWORD;
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD: return FAIL_NOT_FOUND;
        default: return FAIL_LOST;
    }
}

static void uplink_lost(int reason) {
    if (ignore_lost > 0) {
        ignore_lost--;
        return;
    }
    associated = false;
    no_ip_at = 0;
    apply_portmap_tab(0);
    const uint32_t wait = rl_retry_delay_ms(attempt++);
    ESP_LOGW(TAG, "uplink lost (reason %d), next attempt in %u ms", reason, (unsigned)wait);
    retry_at = now_ms() + wait;
    set_uplink(UPLINK_WAITING, fail_of(reason));
    update_dns();
}

static void uplink_got_ip(void) {
    esp_netif_ip_info_t info;
    if (!associated || esp_netif_get_ip_info(sta_if, &info) != ESP_OK || !info.ip.addr) return;
    settings_t s;
    settings_get(&s);
    attempt = 0;
    no_ip_at = 0;
    const uint32_t ip = ntohl(info.ip.addr), mask = ntohl(info.netmask.addr);
    const bool conflict = rl_subnets_overlap(ip, mask, s.ap_ip, 0xFFFFFF00);
    lock();
    status.uplink = UPLINK_UP;
    status.uplink_count++;
    status.fail = FAIL_NONE;
    status.ip = ip;
    status.mask = mask;
    status.gw = ntohl(info.gw.addr);
    status.conflict_ip = conflict ? rl_pick_ap_ip(ip, mask, s.ap_ip) : 0;
    unlock();
    update_gate();
    esp_netif_set_default_netif(sta_if);
    hooks_install(sta_if, ap_if);
    apply_portmap_tab(info.ip.addr);
    update_dns();
    ESP_LOGI(TAG, "uplink is up%s", conflict ? ", same addresses as the own network" : "");
}

// --- scan -----------------------------------------------------------------------------------------

static void start_scan(void) {
    lock();
    const uplink_state_t u = status.uplink;
    status.scanning = true;
    unlock();
    scan_wanted = false;
    if (u == UPLINK_CONNECTING || u == UPLINK_GETTING_IP) {  // the radio cannot do both
        disconnect_uplink();
        set_uplink(UPLINK_WAITING, FAIL_NONE);
    }
    retry_at = 0;  // resumes when the scan is done
    const wifi_scan_config_t c = {.show_hidden = false, .scan_time.active = {.min = 60, .max = 120}};
    const esp_err_t err = esp_wifi_scan_start(&c, false);
    scan_until = now_ms() + SCAN_TIMEOUT_MS;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan: %s", esp_err_to_name(err));
        scan_until = now_ms() + 500;
        scan_wanted = true;  // again after a moment
    }
}

static int by_rssi(const void *a, const void *b) {
    return ((const router_scan_t *)b)->rssi - ((const router_scan_t *)a)->rssi;
}

static void finish_scan(bool ok) {
    scan_until = 0;
    uint16_t n = 0;
    router_scan_t *list = calloc(ROUTER_MAX_SCAN, sizeof(*list));
    int len = 0;
    if (ok && list && esp_wifi_scan_get_ap_num(&n) == ESP_OK && n) {
        wifi_ap_record_t r;
        while (n-- && esp_wifi_scan_get_ap_record(&r) == ESP_OK) {
            if (!r.ssid[0]) continue;
            int i = 0;
            while (i < len && strcmp(list[i].ssid, (const char *)r.ssid)) i++;
            if (i == len && len == ROUTER_MAX_SCAN) continue;
            if (i < len && list[i].rssi >= r.rssi) continue;
            if (i == len) len++;
            strlcpy(list[i].ssid, (const char *)r.ssid, sizeof(list[i].ssid));
            list[i].rssi = r.rssi;
            list[i].open = r.authmode == WIFI_AUTH_OPEN;
            list[i].supported = r.authmode == WIFI_AUTH_OPEN || r.authmode == WIFI_AUTH_WPA_PSK ||
                                r.authmode == WIFI_AUTH_WPA2_PSK || r.authmode == WIFI_AUTH_WPA_WPA2_PSK ||
                                r.authmode == WIFI_AUTH_WPA3_PSK || r.authmode == WIFI_AUTH_WPA2_WPA3_PSK;
        }
    }
    esp_wifi_clear_ap_list();
    if (len) qsort(list, len, sizeof(*list), by_rssi);
    lock();
    if (len) memcpy(scan_list, list, len * sizeof(*list));
    scan_len = len;
    status.scanning = false;
    status.scan_count++;
    const uplink_state_t u = status.uplink;
    unlock();
    free(list);
    if (u == UPLINK_WAITING) retry_at = now_ms() + 1000;
}

// --- task -----------------------------------------------------------------------------------------

static void tick(void) {
    static uint64_t last_down, last_up;
    static int64_t last_at;
    uint64_t down, up;
    hooks_uplink_bytes(&down, &up);
    const int64_t now = now_ms();
    if (now - last_at < TICK_MS) return;
    wifi_ap_record_t ap;
    const bool have = associated && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    uint8_t channel = 0;
    wifi_second_chan_t second;
    esp_wifi_get_channel(&channel, &second);
    wifi_sta_list_t list = {0};
    esp_wifi_ap_get_sta_list(&list);
    lock();
    status.down_bytes = down;
    status.up_bytes = up;
    status.down_bps = rl_rate_bps(last_down, down, (uint32_t)(now - last_at));
    status.up_bps = rl_rate_bps(last_up, up, (uint32_t)(now - last_at));
    status.rssi = have ? ap.rssi : 0;
    status.channel = channel;
    status.clients = status.ap_up ? list.num : 0;
    status.login_ms = login_until > now ? (uint32_t)(login_until - now) : 0;
    status.retry_in_ms = retry_at > now ? (uint32_t)(retry_at - now) : 0;
    unlock();
    last_down = down;
    last_up = up;
    last_at = now;
}

static esp_err_t default_in_lwip(void *t) {
    netif_set_default(t ? t : esp_netif_get_netif_impl(sta_if));
    return ESP_OK;
}

static void apply_tunnel(void) {
    lock();
    const bool use = tunnel && status.uplink == UPLINK_UP;
    status.tunnel = use;
    unlock();
    if (use) hooks_set_tunnel(tunnel, tunnel_mss);
    update_gate();
    if (use) {
        esp_netif_tcpip_exec(default_in_lwip, tunnel);
        update_dns();
    } else {
        update_dns();
        esp_netif_tcpip_exec(default_in_lwip, NULL);
        hooks_set_tunnel(NULL, 0);
    }
}

static void handle(const msg_t *m) {
    switch (m->type) {
        case M_STA_CONNECTED:
            if (!associated) break;
            set_uplink(UPLINK_GETTING_IP, FAIL_NONE);
            no_ip_at = now_ms() + NO_IP_MS;
            hooks_install(sta_if, ap_if);
            break;
        case M_STA_LOST: uplink_lost(m->reason); break;
        case M_GOT_IP: uplink_got_ip(); break;
        case M_LOST_IP:
            if (!associated) break;
            apply_portmap_tab(0);
            set_uplink(UPLINK_GETTING_IP, FAIL_NO_IP);
            update_dns();
            break;
        case M_AP_START: ap_started(); break;
        case M_SCAN_DONE:
            if (scan_until && !scan_wanted) finish_scan(m->reason == 0);
            break;
        case M_UPLINK:
            disconnect_uplink();
            attempt = 0;
            set_uplink(UPLINK_WAITING, FAIL_NONE);
            retry_at = now_ms() + 300;
            update_dns();
            break;
        case M_AP:
            // Off and on again: AP_START then sets up NAT, counters and DNS in one place.
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_STA));
            configure_ap();
            break;
        case M_DNS: update_dns(); break;
        case M_VPN:
            update_gate();
            update_dns();
            break;
        case M_LOGIN:
            login_until = m->reason ? now_ms() + ROUTER_LOGIN_MS : 0;
            update_gate();
            update_dns();
            break;
        case M_TUNNEL:
            apply_tunnel();
            xSemaphoreGive(tunnel_done);
            break;
        case M_SCAN:
            if (!scan_until) start_scan();
            break;
    }
}

static void task(void *arg) {
    esp_task_wdt_add(NULL);
    for (;;) {
        esp_task_wdt_reset();
        msg_t m;
        if (xQueueReceive(queue, &m, pdMS_TO_TICKS(250))) handle(&m);
        const int64_t now = now_ms();
        if (no_ip_at && now >= no_ip_at) {
            no_ip_at = 0;
            set_uplink(UPLINK_GETTING_IP, FAIL_NO_IP);
        }
        if (login_until && now >= login_until) post(M_LOGIN, 0);
        if (scan_until && now >= scan_until) {
            if (scan_wanted) start_scan();
            else finish_scan(false);
        }
        if (retry_at && now >= retry_at && !scan_until) connect_uplink();
        tick();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_STA_CONNECTED) post(M_STA_CONNECTED, 0);
        else if (id == WIFI_EVENT_STA_DISCONNECTED) post(M_STA_LOST, ((wifi_event_sta_disconnected_t *)data)->reason);
        else if (id == WIFI_EVENT_AP_START) post(M_AP_START, 0);
        else if (id == WIFI_EVENT_AP_STACONNECTED) hooks_client_connected(((wifi_event_ap_staconnected_t *)data)->mac);
        else if (id == WIFI_EVENT_SCAN_DONE) post(M_SCAN_DONE, ((wifi_event_sta_scan_done_t *)data)->status);
    } else if (base == IP_EVENT) {
        if (id == IP_EVENT_STA_GOT_IP) post(M_GOT_IP, 0);
        else if (id == IP_EVENT_STA_LOST_IP) post(M_LOST_IP, 0);
    }
}

void router_start(void) {
    tunnel_done = xSemaphoreCreateBinary();
    queue = xQueueCreate(24, sizeof(msg_t));
    mutex = xSemaphoreCreateMutex();
    load_dhcp_reservations();
    load_portmap_tab();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    sta_if = esp_netif_create_default_wifi_sta();
    ap_if = esp_netif_create_default_wifi_ap();
    esp_log_level_set("wifi", ESP_LOG_WARN);  // its info log contains the network name
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;  // the NVS is shared with T-Boot; everything of ours is in settings
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    settings_t s;
    settings_get(&s);
    update_gate();
    dns_forward_start();
    configure_ap();
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_country_code(s.country, true));
    ESP_ERROR_CHECK(esp_wifi_start());
    set_identity("", false);  // for scans before the first connection
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_ps(WIFI_PS_NONE));
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);  // as T-Boot
    tzset();
    const esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&sntp);
    connect_uplink();
    xTaskCreatePinnedToCore(task, "router", 6144, NULL, 7, NULL, 0);
}

void router_get_status(router_status_t *out) {
    lock();
    *out = status;
    unlock();
}

typedef struct {
    dhcp_lease_info_t leases[ROUTER_MAX_CLIENTS * 2];
    int n;
} lease_list_t;

static esp_err_t read_leases(void *ctx) {
    lease_list_t *l = ctx;
    l->n = dhcps_get_active_leases(l->leases, ROUTER_MAX_CLIENTS * 2);
    return ESP_OK;
}

int router_get_clients(router_client_t *out, int max) {
    wifi_sta_list_t list;
    lock();
    const bool up = status.ap_up;
    unlock();
    if (!up || esp_wifi_ap_get_sta_list(&list) != ESP_OK) return 0;
    lease_list_t *l = calloc(1, sizeof(*l));
    if (!l) return 0;
    esp_netif_tcpip_exec(read_leases, l);
    int n = 0;
    for (; n < list.num && n < max; n++) {
        router_client_t *c = &out[n];
        memset(c, 0, sizeof(*c));
        memcpy(c->mac, list.sta[n].mac, 6);
        c->rssi = list.sta[n].rssi;
        for (int i = 0; i < l->n; i++) {
            if (memcmp(l->leases[i].mac, c->mac, 6)) continue;
            c->ip = ntohl(l->leases[i].ip);
            strlcpy(c->name, l->leases[i].hostname, sizeof(c->name));
        }
        for (int i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
            const struct dhcp_reservation_entry *r = &dhcp_reservations[i];
            if (r->valid && r->name[0] && !memcmp(r->mac, c->mac, 6)) strlcpy(c->name, r->name, sizeof(c->name));
        }
        hooks_client_bytes(c->mac, &c->down_bytes, &c->up_bytes);
    }
    free(l);
    return n;
}

void router_apply_uplink(void) { post(M_UPLINK, 0); }
void router_apply_ap(void) { post(M_AP, 0); }
void router_apply_dns(void) { post(M_DNS, 0); }
void router_apply_vpn(void) { post(M_VPN, 0); }
void router_login(bool open) { post(M_LOGIN, open); }

void router_set_tunnel(struct netif *t, uint32_t dns, uint16_t mss) {
    tunnel = t;
    tunnel_dns = dns;
    tunnel_mss = mss;
    const msg_t m = {M_TUNNEL, 0};
    xQueueSend(queue, &m, portMAX_DELAY);
    xSemaphoreTake(tunnel_done, portMAX_DELAY);
}
void router_scan(void) { post(M_SCAN, 0); }

esp_err_t router_set_country(const char *code) { return esp_wifi_set_country_code(code, true); }

esp_err_t router_move_ap(uint32_t new_ip) {
    if (!rl_valid_ap_ip(new_ip)) return ESP_ERR_INVALID_ARG;
    settings_t s;
    settings_get(&s);
    s.ap_ip = new_ip;
    esp_err_t err = settings_save(&s);
    const esp_err_t e2 = move_dhcp_reservations(new_ip);
    const esp_err_t e3 = move_portmaps(new_ip);
    lock();
    if (status.uplink == UPLINK_UP)
        status.conflict_ip = rl_subnets_overlap(status.ip, status.mask, new_ip, 0xFFFFFF00)
                                 ? rl_pick_ap_ip(status.ip, status.mask, new_ip) : 0;
    unlock();
    router_apply_ap();
    return err != ESP_OK ? err : e2 != ESP_OK ? e2 : e3;
}

int router_scan_results(router_scan_t *out, int max) {
    lock();
    const int n = scan_len < max ? scan_len : max;
    memcpy(out, scan_list, n * sizeof(*out));
    unlock();
    return n;
}
