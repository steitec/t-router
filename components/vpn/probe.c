#include "probe.h"

#include <errno.h>
#include <fcntl.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <esp_netif.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

vl_probe_t probe_uplink(const char *host, uint16_t port) {
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *a = NULL;
    if (getaddrinfo(host, "80", &hints, &a) || !a) return PROBE_NO_ANSWER;
    struct sockaddr_in to;
    memcpy(&to, a->ai_addr, sizeof(to));
    to.sin_port = htons(port);
    freeaddrinfo(a);
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return PROBE_NO_ANSWER;
    struct ifreq i = {0};
    esp_netif_get_netif_impl_name(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"), i.ifr_name);
    struct timeval tv = {.tv_sec = 4};
    setsockopt(s, SOL_SOCKET, SO_BINDTODEVICE, &i, sizeof(i));
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    fcntl(s, F_SETFL, O_NONBLOCK);
    char b[700];
    int n = 0, error = 0;
    socklen_t len = sizeof(error);
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    if ((connect(s, (struct sockaddr *)&to, sizeof(to)) == 0 || errno == EINPROGRESS) &&
        select(s + 1, NULL, &set, NULL, &tv) == 1 && getsockopt(s, SOL_SOCKET, SO_ERROR, &error, &len) == 0 && !error) {
        fcntl(s, F_SETFL, 0);
        const int q = snprintf(b, sizeof(b), "GET /generate_204 HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", host);
        if (send(s, b, q, 0) == q)
            for (int r; n < (int)sizeof(b) - 1 && (r = recv(s, b + n, sizeof(b) - 1 - n, 0)) > 0; n += r) {}
    }
    close(s);
    b[n] = 0;
    int status = 0;
    if (sscanf(b, "HTTP/1.%*d %d", &status) != 1) return PROBE_NO_ANSWER;
    const char *date = strcasestr(b, "\r\ndate: ");
    const int64_t t = date ? vl_http_date(date + 8) : 0;
    if (t && time(NULL) < 1780000000) {  // NTP may be blocked here; WireGuard needs the time
        const struct timeval now = {.tv_sec = t};
        settimeofday(&now, NULL);
    }
    return vl_probe(status);
}
