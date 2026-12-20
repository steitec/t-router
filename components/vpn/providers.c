#include "providers.h"

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <mbedtls/base64.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <stdlib.h>
#include <string.h>

#include "provider_key.h"
#include "settings.h"

#define URL "https://raw.githubusercontent.com/steitec/t-router/main/providers.json"

bool providers_possible(void) { return PROVIDER_KEY[0] != 0; }

void providers_load(providers_t *out) {
    if (settings_load_blob("providers", out, sizeof(*out)) != ESP_OK || out->version <= providers_builtin.version)
        *out = providers_builtin;
}

static int download(const char *url, char *out, int max) {
    const esp_http_client_config_t c = {.url = url, .timeout_ms = 10000, .crt_bundle_attach = esp_crt_bundle_attach,
                                        .user_agent = "t-router", .buffer_size = 2048};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    int n = 0;
    if (h && esp_http_client_open(h, 0) == ESP_OK && esp_http_client_fetch_headers(h) >= 0 &&
        esp_http_client_get_status_code(h) == 200) n = esp_http_client_read_response(h, out, max);
    if (h) esp_http_client_cleanup(h);
    return n;
}

static bool signed_by_us(const char *data, size_t len, const char *signature) {
    uint8_t key[128], sig[80], hash[32];
    size_t key_len = 0, sig_len = 0;
    size_t b64 = strspn(signature, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=");
    if (mbedtls_base64_decode(key, sizeof(key), &key_len, (const uint8_t *)PROVIDER_KEY, strlen(PROVIDER_KEY)) ||
        mbedtls_base64_decode(sig, sizeof(sig), &sig_len, (const uint8_t *)signature, b64)) return false;
    mbedtls_sha256((const uint8_t *)data, len, hash, 0);
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    const bool ok = !mbedtls_pk_parse_public_key(&pk, key, key_len) &&
                    !mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, sizeof(hash), sig, sig_len);
    mbedtls_pk_free(&pk);
    return ok;
}

bool providers_update(providers_t *current) {
    if (!providers_possible()) return false;
    char *json = calloc(1, PROVIDERS_MAX + 1);
    char sig[160] = "";
    bool stored = false;
    if (json) {
        const int n = download(URL, json, PROVIDERS_MAX);
        providers_t p;
        if (n > 0 && n < PROVIDERS_MAX && download(URL ".sig", sig, sizeof(sig) - 1) > 0) {
            if (!signed_by_us(json, n, sig)) ESP_LOGW("vpn", "provider list: wrong signature");
            else if (providers_parse(json, &p) && p.version > current->version) {
                *current = p;
                stored = settings_save_blob("providers", &p, sizeof(p)) == ESP_OK;
            }
        }
    }
    free(json);
    return stored;
}
