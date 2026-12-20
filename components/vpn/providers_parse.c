#include <cJSON.h>
#include <string.h>

#include "providers.h"
#include "router_logic.h"

const providers_t providers_builtin = {.version = 1, .api = "v0a5641", .ports = {2408, 500, 1701, 4500}};

static bool text(const cJSON *o, const char *key, const char *allowed, char *out, size_t size) {
    const cJSON *i = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!i) return true;  // optional
    const char *s = cJSON_GetStringValue(i);
    if (!s || strlen(s) >= size) return false;
    for (const char *c = s; *c; c++)
        if (*c < 32 || *c > 126 || (allowed && !strchr(allowed, *c))) return false;
    strcpy(out, s);
    return true;
}

static bool read(const cJSON *j, providers_t *p) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "version"), *w = cJSON_GetObjectItemCaseSensitive(j, "warp");
    const cJSON *ports = cJSON_GetObjectItemCaseSensitive(w, "ports");
    if (!cJSON_IsNumber(v) || v->valuedouble < 1 || v->valuedouble > 1e9 || !cJSON_IsObject(w) || !cJSON_IsArray(ports)) return false;
    p->version = (uint32_t)v->valuedouble;
    const int n = cJSON_GetArraySize(ports);
    if (n < 1 || n > VP_PORTS) return false;
    for (int i = 0; i < n; i++) {
        const cJSON *e = cJSON_GetArrayItem(ports, i);
        if (!cJSON_IsNumber(e) || e->valuedouble < 1 || e->valuedouble > 65535) return false;
        p->ports[i] = (uint16_t)e->valuedouble;
    }
    uint32_t ip;
    return text(w, "api", "abcdefghijklmnopqrstuvwxyz0123456789", p->api, sizeof(p->api)) && p->api[0] &&
           text(w, "server", NULL, p->server, sizeof(p->server)) && (!p->server[0] || rl_parse_ip(p->server, &ip)) &&
           text(w, "off", NULL, p->off, sizeof(p->off));
}

bool providers_parse(const char *json, providers_t *out) {
    providers_t p;
    memset(&p, 0, sizeof(p));
    cJSON *j = cJSON_Parse(json);
    const bool ok = j && read(j, &p);
    cJSON_Delete(j);
    if (ok) *out = p;
    return ok;
}
