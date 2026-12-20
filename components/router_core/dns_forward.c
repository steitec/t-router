#include "dns_forward.h"

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <string.h>

#define PENDING 48
#define TIMEOUT_US (5 * 1000000LL)
#define PACKET 1500

static const char *TAG = "dns";
static volatile uint32_t want_ap, want_server;

typedef struct {
    struct sockaddr_in client;
    uint16_t client_id, id;
    int64_t sent_at;  // 0 = free
} pending_t;
static pending_t pending[PENDING];

static int open_socket(uint32_t bind_ip, uint16_t port) {
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return -1;
    const struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = bind_ip};
    if (bind(s, (const struct sockaddr *)&a, sizeof(a)) < 0) {
        close(s);
        return -1;
    }
    return s;
}

static void from_client(int in, int out, uint32_t server, uint8_t *buf) {
    struct sockaddr_in from;
    socklen_t len = sizeof(from);
    const int n = recvfrom(in, buf, PACKET, MSG_DONTWAIT, (struct sockaddr *)&from, &len);
    if (n < 12 || (buf[2] & 0x80) || !server) return;  // too short, not a query, no uplink
    const int64_t now = esp_timer_get_time();
    pending_t *p = &pending[0];  // free, else the oldest
    for (int i = 0; i < PENDING; i++)
        if (pending[i].sent_at < p->sent_at) p = &pending[i];
    p->client = from;
    memcpy(&p->client_id, buf, 2);
    p->id = (uint16_t)esp_random();
    p->sent_at = now;
    memcpy(buf, &p->id, 2);
    const struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = server};
    sendto(out, buf, n, 0, (const struct sockaddr *)&to, sizeof(to));
}

static void from_server(int in, int out, uint32_t server, uint8_t *buf) {
    struct sockaddr_in from;
    socklen_t len = sizeof(from);
    const int n = recvfrom(out, buf, PACKET, MSG_DONTWAIT, (struct sockaddr *)&from, &len);
    if (n < 12 || from.sin_addr.s_addr != server || from.sin_port != htons(53)) return;
    uint16_t id;
    memcpy(&id, buf, 2);
    for (int i = 0; i < PENDING; i++) {
        pending_t *p = &pending[i];
        if (!p->sent_at || p->id != id || esp_timer_get_time() - p->sent_at > TIMEOUT_US) continue;
        memcpy(buf, &p->client_id, 2);
        sendto(in, buf, n, 0, (const struct sockaddr *)&p->client, sizeof(p->client));
        p->sent_at = 0;
        return;
    }
}

static void task(void *arg) {
    static uint8_t buf[PACKET];
    int in = -1, out = -1;
    uint32_t ap = 0;
    for (;;) {
        if (ap != want_ap || in < 0 || out < 0) {
            if (in >= 0) close(in);
            if (out >= 0) close(out);
            in = out = -1;
            ap = want_ap;
            if (ap) {
                in = open_socket(ap, 53);
                out = open_socket(INADDR_ANY, 0);
                if (in < 0 || out < 0) ESP_LOGW(TAG, "no socket, trying again");
            }
            if (in < 0 || out < 0) {
                vTaskDelay(pdMS_TO_TICKS(500));
                continue;
            }
        }
        fd_set set;
        FD_ZERO(&set);
        FD_SET(in, &set);
        FD_SET(out, &set);
        struct timeval tv = {.tv_usec = 500000};
        if (select((in > out ? in : out) + 1, &set, NULL, NULL, &tv) <= 0) continue;
        if (FD_ISSET(in, &set)) from_client(in, out, want_server, buf);
        if (FD_ISSET(out, &set)) from_server(in, out, want_server, buf);
    }
}

void dns_forward_start(void) { xTaskCreatePinnedToCore(task, "dns", 4096, NULL, 6, NULL, 0); }

void dns_forward_set(uint32_t ap_ip, uint32_t server) {
    want_server = server;
    want_ap = ap_ip;
}
