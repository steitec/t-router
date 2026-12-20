// A simulated device in the own WiFi, only in test builds (scripts/build.sh --test). Its frames go
// through the same path as those of a real device (counters, DHCP server, NAT), only not over the air.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// mac N | dhcp | dns NAME | ping IP | blast IP PORT SECONDS | fix IP | unfix | forward udp|tcp OUTER INNER |
// unforward udp|tcp OUTER. Answers UDP on every port with an echo and accepts TCP connections.
void virtual_client_command(const char *args);
void virtual_client_boot(void);  // at the start, see "vc bootflow"
void demo_on(void);  // example data on the screens, until the restart; for public screenshots
#ifdef __cplusplus
}
#endif
