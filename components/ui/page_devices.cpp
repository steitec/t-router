#include <string.h>

#include "dhcp_reservations.h"
#include "lwip/def.h"
#include "portmap.h"
#include "router.h"
#include "router_logic.h"
#include "ui_kit.h"

using namespace Kit;

namespace {
std::string ipText(uint32_t ip) {
    char s[16];
    rl_format_ip(ip, s);
    return ip ? s : "-";
}
std::string macText(const uint8_t *m) {
    char s[18];
    snprintf(s, sizeof(s), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    return s;
}
std::string nameOf(const router_client_t &c) { return c.name[0] ? c.name : macText(c.mac); }

router_client_t devices[ROUTER_MAX_CLIENTS + MAX_DHCP_RESERVATIONS];
int deviceCount;
router_client_t device;  // the chosen one

// connected devices, optionally followed by reserved ones that are not here
void load(bool withReserved) {
    deviceCount = router_get_clients(devices, ROUTER_MAX_CLIENTS);
    for (int i = 0; withReserved && i < MAX_DHCP_RESERVATIONS; ++i) {
        const dhcp_reservation_entry &r = dhcp_reservations[i];
        bool known = !r.valid;
        for (int k = 0; k < deviceCount && !known; ++k) known = !memcmp(devices[k].mac, r.mac, 6);
        if (known) continue;
        router_client_t &d = devices[deviceCount++];
        d = {};
        memcpy(d.mac, r.mac, 6);
        d.ip = ntohl(r.ip);
        strlcpy(d.name, r.name, sizeof(d.name));
    }
}

const char *storeError(esp_err_t e) {
    return e == ESP_ERR_INVALID_STATE ? "Another device has this address"
           : e == ESP_ERR_NO_MEM      ? "The list is full"
                                      : "Could not be stored";
}

// --- one device ---
lv_obj_t *info;
void refreshDevice(lv_timer_t *) {
    load(false);
    bool here = false;
    for (int i = 0; i < deviceCount; ++i)
        if (!memcmp(devices[i].mac, device.mac, 6)) {
            device = devices[i];
            here = true;
        }
    char a[20], b[20];
    rl_format_bytes(device.down_bytes, a, sizeof(a));
    rl_format_bytes(device.up_bytes, b, sizeof(b));
    setText(info, "IP  " + ipText(device.ip) + (lookup_dhcp_reservation(device.mac) ? "  (fixed)" : "") + "\nMAC  " +
                      macText(device.mac) + "\n" +
                      (here ? "Signal  " + std::to_string(device.rssi) + " dBm\n" LV_SYMBOL_DOWN " " + a + "   " LV_SYMBOL_UP " " + b
                            : "not connected"));
}

lv_obj_t *fName, *fIp, *fError;
void showFixedIp();
void showForward();

void showDevice() {
    lv_obj_t *c = screen(nameOf(device).c_str(), Ui::showDevices);
    info = label(c, "");
    focus(button(c, "Fixed IP", [](lv_event_t *) { showFixedIp(); }));
    button(c, "Forward a port", [](lv_event_t *) { showForward(); });
    refreshDevice(nullptr);
    poll(refreshDevice, 1000);
}

void removeFixedIp() {
    del_portmaps_to(htonl(device.ip));
    del_dhcp_reservation(device.mac);
    Ui::showDevices();
}

void showFixedIp() {
    const uint32_t reserved = ntohl(lookup_dhcp_reservation(device.mac));
    lv_obj_t *c = screen("Fixed IP", showDevice);
    fName = field(c, "Name", device.name, "e.g. raspi", false, DHCP_RESERVATION_NAME_LEN - 1);
    fIp = field(c, "IP address", reserved || device.ip ? ipText(reserved ? reserved : device.ip) : "", nullptr, false, 15);
    primary(button(c, "Save", [](lv_event_t *) {
        router_status_t r;
        router_get_status(&r);
        uint32_t ip;
        if (!rl_parse_ip(text(fIp).c_str(), &ip) || !rl_reservation_ok(ip, r.ap_ip)) {
            setText(fError, "Must be in the network of " + ipText(r.ap_ip) + ", but not the router itself");
            return;
        }
        load(false);
        for (int i = 0; i < deviceCount; ++i)
            if (devices[i].ip == ip && memcmp(devices[i].mac, device.mac, 6)) {
                setText(fError, nameOf(devices[i]) + " uses this address at the moment");
                return;
            }
        const uint32_t old = lookup_dhcp_reservation(device.mac);
        const esp_err_t e = add_dhcp_reservation(device.mac, htonl(ip), text(fName).c_str());
        if (e != ESP_OK) {
            setText(fError, storeError(e));
            return;
        }
        if (old && old != htonl(ip)) {  // forwards follow the device
            for (int i = 0; i < PORTMAP_MAX; ++i) {
                const portmap_table_entry p = portmap_tab[i];
                if (p.valid && p.daddr == old) add_portmap(p.proto, p.mport, htonl(ip), p.dport);
            }
        }
        const bool now = device.ip == ip;
        strlcpy(device.name, text(fName).c_str(), sizeof(device.name));
        if (now) showDevice();
        else message("Fixed IP", "Saved. The device gets the address the next time it connects.", showDevice);
    }));
    if (reserved)
        button(c, "Remove", [](lv_event_t *) {
            confirm("Remove the fixed IP?", "Port forwards to this device are removed too.", "Remove", removeFixedIp, showFixedIp);
        });
    fError = label(c, "", kRed);
    focus(fName);
}

// --- port forwards ---
bool udp;
bool fromPorts;
lv_obj_t *fOuter, *fInner, *bProto;

void saveForward(lv_event_t *) {
    router_status_t r;
    router_get_status(&r);
    uint16_t outer, inner;
    if (!rl_parse_port(text(fOuter).c_str(), &outer) || !rl_parse_port(text(fInner).c_str(), &inner)) {
        setText(fError, "Ports are numbers from 1 to 65535");
        return;
    }
    for (const portmap_table_entry &p : portmap_tab)
        if (p.valid && p.mport == outer && p.proto == (udp ? PROTO_UDP : PROTO_TCP)) {
            setText(fError, "This outer port is already forwarded");
            return;
        }
    uint32_t ip = lookup_dhcp_reservation(device.mac);
    bool fixed = false;
    if (!ip) {  // the target must not change its address
        if (!rl_reservation_ok(device.ip, r.ap_ip)) {
            setText(fError, "The device has no address yet");
            return;
        }
        ip = htonl(device.ip);
        const esp_err_t e = add_dhcp_reservation(device.mac, ip, device.name);
        if (e != ESP_OK) {
            setText(fError, storeError(e));
            return;
        }
        fixed = true;
    }
    const esp_err_t e = add_portmap(udp ? PROTO_UDP : PROTO_TCP, outer, ip, inner);
    if (e != ESP_OK) setText(fError, storeError(e));
    else if (fixed) message("Port forward", "Saved. " + nameOf(device) + " now has the fixed IP " + ipText(ntohl(ip)) + ".", Ui::showPorts);
    else Ui::showPorts();
}

void pickDevice();

void showForward() {
    udp = false;
    lv_obj_t *c = screen("New port forward", fromPorts ? pickDevice : showDevice);
    label(c, "to " + nameOf(device) + "  " + ipText(device.ip), kGrey);
    bProto = button(c, "Protocol: TCP", [](lv_event_t *) {
        udp = !udp;
        lv_label_set_text(lv_obj_get_child(bProto, 0), udp ? "Protocol: UDP" : "Protocol: TCP");
    });
    fOuter = field(c, "Outer port", "", "8080", false, 5);
    fInner = field(c, "Inner port", "", "80", false, 5);
    lv_textarea_set_accepted_chars(fOuter, "0123456789");
    lv_textarea_set_accepted_chars(fInner, "0123456789");
    primary(button(c, "Save", saveForward));
    fError = label(c, "", kRed);
    focus(fOuter);
}

void pickDevice() {
    fromPorts = true;
    load(true);
    lv_obj_t *c = screen("Forward to which device?", Ui::showPorts);
    if (!deviceCount) label(c, "Connect the device to your WiFi first.", kGrey);
    for (int i = 0; i < deviceCount; ++i)
        listRow(c, nameOf(devices[i]), ipText(devices[i].ip), [](lv_event_t *e) {
            device = devices[indexOf(e)];
            showForward();
        }, i);
}

// --- device list ---
std::string listKey() {
    std::string k;
    for (int i = 0; i < deviceCount; ++i) k += nameOf(devices[i]) + ipText(devices[i].ip);
    return k;
}
std::string shownKey;
void refreshList(lv_timer_t *) {
    load(false);
    if (listKey() != shownKey) Ui::showDevices();
}

portmap_table_entry removing;
}  // namespace

namespace Ui {
void showDevices() {
    section(kViolet);
    fromPorts = false;
    load(false);
    shownKey = listKey();
    lv_obj_t *c = screen("Devices", showHome);
    if (!deviceCount) label(c, "No device is connected to your WiFi.", kGrey);
    lv_obj_t *first = nullptr;
    for (int i = 0; i < deviceCount; ++i) {
        lv_obj_t *r = listRow(c, nameOf(devices[i]), ipText(devices[i].ip), [](lv_event_t *e) {
            device = devices[indexOf(e)];
            showDevice();
        }, i);
        if (!first) first = r;
    }
    if (!first) primary(button(c, "Show QR code", [](lv_event_t *) { showQr(); }));
    else focus(first);
    poll(refreshList, 1000);
}

void showReservations() {
    lv_obj_t *c = screen("Fixed IPs", showMore);
    bool any = false;
    for (int i = 0; i < MAX_DHCP_RESERVATIONS; ++i) {
        const dhcp_reservation_entry &r = dhcp_reservations[i];
        if (!r.valid) continue;
        any = true;
        listRow(c, r.name[0] ? r.name : macText(r.mac), ipText(ntohl(r.ip)), [](lv_event_t *e) {
            const dhcp_reservation_entry &x = dhcp_reservations[indexOf(e)];
            fromPorts = false;
            device = {};
            memcpy(device.mac, x.mac, 6);
            device.ip = ntohl(x.ip);
            strlcpy(device.name, x.name, sizeof(device.name));
            showFixedIp();
        }, i);
    }
    if (!any) label(c, "None. Choose a device under Devices to give it a fixed IP.", kGrey);
}

void showPorts() {
    section(kAmber);
    lv_obj_t *f;
    lv_obj_t *c = screen("Port forwards", showHome, &f);
    router_status_t r;
    router_get_status(&r);
    if (r.tunnel || r.blocked)
        label(c, "With the VPN reachable only from the uplink's own network.", kGrey, &lv_font_montserrat_12);
    bool any = false;
    for (int i = 0; i < PORTMAP_MAX; ++i) {
        const portmap_table_entry &p = portmap_tab[i];
        if (!p.valid) continue;
        any = true;
        listRow(c, std::string(p.proto == PROTO_UDP ? "UDP " : "TCP ") + std::to_string(p.mport),
                LV_SYMBOL_RIGHT " " + ipText(ntohl(p.daddr)) + ":" + std::to_string(p.dport), [](lv_event_t *e) {
                    removing = portmap_tab[indexOf(e)];
                    confirm("Remove the forward?",
                            std::string(removing.proto == PROTO_UDP ? "UDP " : "TCP ") + std::to_string(removing.mport) +
                                " to " + ipText(ntohl(removing.daddr)) + ":" + std::to_string(removing.dport),
                            "Remove", [] {
                                del_portmap(removing.proto, removing.mport);
                                showPorts();
                            }, showPorts);
                }, i);
    }
    if (!any) label(c, "None. A forward makes a device behind t-router reachable from the uplink's network.", kGrey);
    focus(primary(button(f, LV_SYMBOL_PLUS " New", [](lv_event_t *) { pickDevice(); }, nullptr, true)));
}
}  // namespace Ui
