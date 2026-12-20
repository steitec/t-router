#include "vpn.h"

#include <esp_log.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lwip/netdb.h>
#include <string.h>
#include <time.h>

#include "probe.h"
#include "providers.h"
#include "router.h"
#include "router_logic.h"
#include "settings.h"
#include "tunnel.h"
#include "vpn_logic.h"
#include "warp.h"

static const char *TAG = "vpn";
#define PORT_MS 8000         // without an answer the next port is tried
#define PROBE_AFTER_MS 2000  // a working tunnel needs no check for a login page
#define PROBE_EVERY_MS 10000
#define PROBE_LOGIN_MS 4000  // while the user is logging in
#define REGISTER_EVERY_MS 30000
#define LIST_AFTER_MS (5 * 60000)      // provider list: first look, only through the VPN
#define LIST_EVERY_MS (24 * 3600000LL)

static SemaphoreHandle_t mutex;
static vpn_status_t status;
static volatile bool reload = true, want_delete, want_update, accepted;

// --- vpn task only ---
static vpn_profile_t profile;
static bool have_profile, offered;
static unsigned uplink_seen;
static int port_index, ports_tried;
static int64_t connect_at, probe_at, register_at;
static uint32_t server;
static providers_t providers;
static int64_t list_at = LIST_AFTER_MS;
static vl_probe_t last_probe;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void set_state(vpn_state_t s) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    const bool changed = status.state != s;
    status.state = s;
    xSemaphoreGive(mutex);
    if (changed) ESP_LOGI(TAG, "state %d", s);
}
static void set_error(const char *e) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    strlcpy(status.error, e, sizeof(status.error));
    xSemaphoreGive(mutex);
}

static const char *blob(uint32_t kind) { return kind == VPN_KIND_FILE ? "vpn_file" : "vpn_warp"; }
static bool load(uint32_t kind, vpn_profile_t *p) {
    return settings_load_blob(blob(kind), p, sizeof(*p)) == ESP_OK && vp_valid(p);
}

static void withdraw(void) {  // the router stops using the tunnel
    if (offered) router_set_tunnel(NULL, 0, 0);
    offered = false;
}

static void load_profile(const settings_t *s) {
    withdraw();
    tunnel_close();
    vpn_profile_t p;
    const bool warp = load(VPN_KIND_WARP, &p), file = load(VPN_KIND_FILE, &p);
    have_profile = load(s->vpn_kind, &profile);
    memset(&p, 0, sizeof(p));
    if (have_profile && s->vpn_kind == VPN_KIND_WARP) {
        memcpy(profile.ports, providers.ports, sizeof(profile.ports));
        if (providers.server[0]) strlcpy(profile.host, providers.server, sizeof(profile.host));
    }
    port_index = 0;
    server = 0;
    connect_at = 0;
    xSemaphoreTake(mutex, portMAX_DELAY);
    status.registered = warp;
    status.have_file = file;
    strlcpy(status.provider, have_profile ? profile.name : s->vpn_kind == VPN_KIND_FILE ? "own file" : "Cloudflare WARP",
            sizeof(status.provider));
    xSemaphoreGive(mutex);
}

static uint32_t resolve(const char *host) {
    uint32_t ip = 0;
    if (rl_parse_ip(host, &ip)) return ip;
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM};
    struct addrinfo *a = NULL;
    if (!getaddrinfo(host, NULL, &hints, &a) && a) ip = lwip_ntohl(((struct sockaddr_in *)a->ai_addr)->sin_addr.s_addr);
    if (a) freeaddrinfo(a);
    return ip;
}

static void connect_next(bool first) {
    if (first) ports_tried = 0;  // keep the port that worked last time
    else {
        port_index = (port_index + 1) % VP_PORTS;
        ports_tried++;
    }
    if (!profile.ports[port_index]) port_index = 0;
    connect_at = now_ms();
    if (!server) server = resolve(profile.host);
    if (!server) {
        set_error("The VPN server's name is unknown");
        return;
    }
    if (!tunnel_netif() && !tunnel_open(&profile)) {
        set_error("The tunnel could not be created");
        return;
    }
    tunnel_connect(server, profile.ports[port_index]);
}

static void delete_registration(void) {
    vpn_profile_t p;
    const bool have = load(VPN_KIND_WARP, &p);
    settings_t s;
    settings_get(&s);
    if (have && !warp_delete(&providers, &p)) set_error("Deleted here, but Cloudflare did not answer");
    else set_error("");
    memset(&p, 0, sizeof(p));
    settings_erase_blob(blob(VPN_KIND_WARP));
    if (s.vpn_kind == VPN_KIND_WARP) {
        s.vpn_on = false;
        settings_save(&s);
        router_apply_vpn();
    }
    reload = true;
}

// Returns true if the tunnel may be started
static bool ready(const settings_t *s, const router_status_t *r) {
    const int64_t now = now_ms();
    if (time(NULL) < 1780000000) {
        set_state(VPN_CONNECTING);  // the check below brings the time if NTP does not
        return false;
    }
    if (have_profile) return true;
    if (s->vpn_kind != VPN_KIND_WARP || !accepted) {
        set_state(VPN_SETUP);
        return false;
    }
    if (providers.off[0]) {
        set_error(providers.off);
        set_state(VPN_SETUP);
        return false;
    }
    if (register_at && now - register_at < REGISTER_EVERY_MS) return false;
    if (last_probe == PROBE_LOGIN) return false;
    set_state(VPN_REGISTERING);
    char error[64] = "";
    vpn_profile_t p;
    if (warp_register(&providers, &p, error, sizeof(error))) {
        if (settings_save_blob(blob(VPN_KIND_WARP), &p, sizeof(p)) != ESP_OK) strlcpy(error, "The access data could not be stored", sizeof(error));
        reload = true;  // applies the provider list, too
        memset(&p, 0, sizeof(p));
        xSemaphoreTake(mutex, portMAX_DELAY);
        status.registered = true;
        xSemaphoreGive(mutex);
        register_at = 0;
    } else {
        set_state(VPN_SETUP);
        register_at = now_ms();
    }
    set_error(error);
    return false;
}

static void check_login(const settings_t *s, bool open) {
    const int64_t now = now_ms();
    if (now < probe_at) return;
    // Both answer with an empty 204. Cloudflare only after its terms were accepted.
    last_probe = probe_uplink(s->vpn_kind == VPN_KIND_WARP ? "cp.cloudflare.com" : "connectivitycheck.gstatic.com", 80);
    ESP_LOGI(TAG, "login check: %d", last_probe);
    probe_at = now_ms() + (open ? PROBE_LOGIN_MS : PROBE_EVERY_MS);
    if (open && last_probe == PROBE_INTERNET) router_login(false);
}

static void step(void) {
    settings_t s;
    router_status_t r;
    if (want_delete) {
        want_delete = false;
        delete_registration();
    }
    settings_get(&s);
    if (reload) {
        reload = false;
        load_profile(&s);
    }
    router_get_status(&r);
    if (want_update || (status.state == VPN_ON && now_ms() >= list_at)) {
        want_update = false;
        list_at = now_ms() + LIST_EVERY_MS;
        if (providers_update(&providers)) reload = true;
    }
    const bool up = r.uplink == UPLINK_UP;
    if (r.uplink_count != uplink_seen || !up) {  // another network: start again, the old session says nothing
        withdraw();
        uplink_seen = r.uplink_count;
        connect_at = 0;
        register_at = 0;
        last_probe = PROBE_NO_ANSWER;
        probe_at = now_ms() + PROBE_AFTER_MS;
        if (profile.host[0] && !rl_parse_ip(profile.host, &server)) server = 0;
        set_error("");
    }
    const vl_input_t in = {.on = s.vpn_on, .lock = s.vpn_lock, .uplink_up = up, .trusted = r.trusted, .login = r.login_ms != 0};
    if (!vl_want_tunnel(&in)) {
        withdraw();
        if (tunnel_netif()) tunnel_close();
        connect_at = 0;
        set_state(!s.vpn_on ? VPN_OFF : !up ? VPN_NO_UPLINK : in.login ? VPN_LOGIN_OPEN : VPN_TRUSTED);
        if (s.vpn_on && in.login) check_login(&s, true);
        return;
    }
    if (ready(&s, &r)) {
        if (!connect_at) connect_next(true);
        if (tunnel_up()) {
            if (!offered) {
                ESP_LOGI(TAG, "tunnel is up after %d ms", (int)(now_ms() - connect_at));
                router_set_tunnel(tunnel_netif(), profile.dns, profile.mtu - 40);
                offered = true;
                last_probe = PROBE_NO_ANSWER;
                set_error("");
            }
            ports_tried = 0;
            connect_at = now_ms();
            probe_at = now_ms() + PROBE_AFTER_MS;
            set_state(VPN_ON);
            return;
        }
        withdraw();
        if (now_ms() - connect_at > PORT_MS) connect_next(false);
        set_state(last_probe == PROBE_LOGIN                                        ? VPN_LOGIN
                  : ports_tried >= (profile.ports[1] ? VP_PORTS : 2) ? VPN_UNREACHABLE : VPN_CONNECTING);
        if (status.state == VPN_UNREACHABLE && s.vpn_kind == VPN_KIND_WARP && providers.off[0]) set_error(providers.off);
    } else if (last_probe == PROBE_LOGIN) set_state(VPN_LOGIN);
    check_login(&s, false);
}

static void task(void *arg) {
    for (;;) {
        step();
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

void vpn_start(void) {
    mutex = xSemaphoreCreateMutex();
    providers_load(&providers);
    status.can_update = providers_possible();
    settings_t s;
    settings_get(&s);
    accepted = s.vpn_on && s.vpn_kind == VPN_KIND_WARP;  // can only be switched on by accepting
    xTaskCreatePinnedToCore(task, "vpn", 8192, NULL, 5, NULL, 1);
}

void vpn_get_status(vpn_status_t *out) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    *out = status;
    xSemaphoreGive(mutex);
}

void vpn_apply(void) {
    router_apply_vpn();
    reload = true;
}

void vpn_accept_warp(void) {
    settings_t s;
    settings_get(&s);
    s.vpn_on = s.vpn_asked = true;
    s.vpn_kind = VPN_KIND_WARP;
    settings_save(&s);
    accepted = true;
    register_at = 0;
    vpn_apply();
}

esp_err_t vpn_use_file(const vpn_profile_t *p) {
    const esp_err_t err = settings_save_blob(blob(VPN_KIND_FILE), p, sizeof(*p));
    if (err != ESP_OK) return err;
    settings_t s;
    settings_get(&s);
    s.vpn_on = s.vpn_asked = true;
    s.vpn_kind = VPN_KIND_FILE;
    settings_save(&s);
    vpn_apply();
    return ESP_OK;
}

void vpn_update_providers(void) { want_update = true; }
void vpn_delete_registration(void) { want_delete = true; }
