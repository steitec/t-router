#include "warp.h"

#include <cJSON.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <mbedtls/base64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "router_logic.h"
#include "tunnel.h"

#define API "https://api.cloudflareclient.com/%s/reg"
#define MAX_ANSWER 8192

// Returns the HTTP status, 0 = no connection. answer: MAX_ANSWER bytes or NULL.
static int request(esp_http_client_method_t method, const char *url, const char *token, const char *body, char *answer) {
    const esp_http_client_config_t c = {.url = url, .method = method, .timeout_ms = 10000,
                                        .crt_bundle_attach = esp_crt_bundle_attach, .user_agent = "t-router/0.2",
                                        .disable_auto_redirect = true, .buffer_size = 2048};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return 0;
    esp_http_client_set_header(h, "Content-Type", "application/json; charset=UTF-8");
    char auth[64];
    if (token) {
        snprintf(auth, sizeof(auth), "Bearer %s", token);
        esp_http_client_set_header(h, "Authorization", auth);
    }
    const int len = body ? (int)strlen(body) : 0;
    int status = 0;
    if (esp_http_client_open(h, len) == ESP_OK && esp_http_client_write(h, body ? body : "", len) == len &&
        esp_http_client_fetch_headers(h) >= 0) {
        status = esp_http_client_get_status_code(h);
        if (answer) {
            const int n = esp_http_client_read_response(h, answer, MAX_ANSWER - 1);
            answer[n > 0 ? n : 0] = 0;
        }
    }
    esp_http_client_cleanup(h);
    return status;
}

static const char *str(const cJSON *o, const char *key) {
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItem(o, key));
    return s ? s : "";
}

static bool read_answer(const cJSON *j, vpn_profile_t *p) {
    const cJSON *config = cJSON_GetObjectItem(j, "config");
    const cJSON *peer = cJSON_GetArrayItem(cJSON_GetObjectItem(config, "peers"), 0);
    const cJSON *addr = cJSON_GetObjectItem(cJSON_GetObjectItem(config, "interface"), "addresses");
    char host[64];
    strlcpy(host, str(cJSON_GetObjectItem(peer, "endpoint"), "v4"), sizeof(host));
    host[strcspn(host, ":")] = 0;  // the address: a name would be visible to this WiFi
    uint32_t ip;
    if (!rl_parse_ip(host, &ip)) return false;
    strcpy(p->host, host);
    size_t n = 0;
    const char *id = str(config, "client_id");
    if (mbedtls_base64_decode(p->reserved, 3, &n, (const uint8_t *)id, strlen(id)) || n != 3) return false;
    strlcpy(p->id, str(j, "id"), sizeof(p->id));
    strlcpy(p->token, str(j, "token"), sizeof(p->token));
    return vp_key_decode(str(peer, "public_key"), p->peer_key) && rl_parse_ip(str(addr, "v4"), &p->ip) && p->id[0] && p->token[0];
}

bool warp_register(const providers_t *where, vpn_profile_t *out, char *error, size_t size) {
    vpn_profile_t p = {.version = VP_VERSION, .dns = 0x01010101, .ports = {2408, 500, 1701, 4500}, .mtu = 1280,
                       .keepalive = 25, .name = "Cloudflare WARP"};
    uint8_t public_key[32];
    char key[45], tos[32], body[400], url[80];
    snprintf(url, sizeof(url), API, where->api);
    tunnel_make_keys(p.private_key, public_key);
    vp_key_encode(public_key, key);
    const time_t now = time(NULL);
    struct tm tm;
    gmtime_r(&now, &tm);
    strftime(tos, sizeof(tos), "%Y-%m-%dT%H:%M:%S.000Z", &tm);
    snprintf(body, sizeof(body),
             "{\"fcm_token\":\"\",\"install_id\":\"\",\"serial_number\":\"\",\"key\":\"%s\",\"key_type\":\"curve25519\","
             "\"tunnel_type\":\"wireguard\",\"locale\":\"en_US\",\"model\":\"t-router\",\"tos\":\"%s\"}", key, tos);
    char *answer = calloc(1, MAX_ANSWER);
    if (!answer) {
        strlcpy(error, "Not enough memory", size);
        return false;
    }
    const int status = request(HTTP_METHOD_POST, url, NULL, body, answer);
    bool ok = false;
    if (!status) strlcpy(error, "No connection to Cloudflare", size);
    else if (status != 200 && status != 201) snprintf(error, size, "Cloudflare refused the registration (%d)", status);
    else {
        cJSON *j = cJSON_Parse(answer);
        ok = j && read_answer(j, &p) && vp_valid(&p);
        cJSON_Delete(j);
        if (!ok) strlcpy(error, "Cloudflare's answer was not understood", size);
    }
    if (ok) *out = p;
    memset(answer, 0, MAX_ANSWER);
    memset(&p, 0, sizeof(p));
    free(answer);
    return ok;
}

bool warp_delete(const providers_t *where, const vpn_profile_t *p) {
    char url[144];
    snprintf(url, sizeof(url), API "/%s", where->api, p->id);
    const int status = request(HTTP_METHOD_DELETE, url, p->token, NULL, NULL);
    return status == 200 || status == 204 || status == 404 || status == 401;
}
