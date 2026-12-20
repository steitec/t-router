#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "providers.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

int main(int argc, char **argv) {
    providers_t p, before;
    char *text = calloc(1, 5000);
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;  // the list in the repository
    CHECK(f && fread(text, 1, 4999, f) > 0);
    if (f) fclose(f);
    CHECK(providers_parse(text, &p));
    if (p.version == providers_builtin.version) CHECK(!memcmp(&p, &providers_builtin, sizeof(p)));
    CHECK(p.version >= providers_builtin.version);
    before = p;
    static const char *const bad[] = {
        "", "{", "[]", "null", "{\"version\":2}", "{\"version\":0,\"warp\":{\"api\":\"a\",\"ports\":[1]}}",
        "{\"version\":\"2\",\"warp\":{\"api\":\"a\",\"ports\":[1]}}", "{\"version\":2,\"warp\":{\"ports\":[1]}}",
        "{\"version\":2,\"warp\":{\"api\":\"../x\",\"ports\":[1]}}", "{\"version\":2,\"warp\":{\"api\":\"a\",\"ports\":[]}}",
        "{\"version\":2,\"warp\":{\"api\":\"a\",\"ports\":[0]}}", "{\"version\":2,\"warp\":{\"api\":\"a\",\"ports\":[70000]}}",
        "{\"version\":2,\"warp\":{\"api\":\"a\",\"ports\":[1,2,3,4,5]}}",
        "{\"version\":2,\"warp\":{\"api\":\"a\",\"ports\":[1],\"server\":\"example.org\"}}",
        "{\"version\":2,\"warp\":{\"api\":\"a\",\"ports\":[1],\"off\":5}}",
        "{\"version\":2,\"warp\":{\"api\":\"aaaaaaaaaaaaaaaaaaaaaaaa\",\"ports\":[1]}}"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
        if (providers_parse(bad[i], &p)) printf("accepted: %s\n", bad[i]), failed++;
        CHECK(!memcmp(&p, &before, sizeof(p)));
    }
    CHECK(providers_parse("{\"version\":7,\"warp\":{\"api\":\"v1\",\"server\":\"1.2.3.4\",\"ports\":[443],\"off\":\"Gone.\"}}", &p));
    CHECK(p.version == 7 && p.ports[0] == 443 && !p.ports[1] && !strcmp(p.off, "Gone.") && !strcmp(p.server, "1.2.3.4"));
    for (size_t n = strlen(text); n-- > 0;) {
        text[n] = 0;
        providers_parse(text, &p);
    }
    free(text);
    if (!failed) puts("ok");
    return failed != 0;
}
