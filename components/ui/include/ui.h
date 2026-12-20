#pragma once
#include <lvgl.h>

#include <string>

// Screens of t-router (320x240). Each show*() builds a new screen and focuses its first widget.
namespace Ui {
void begin();
void showHome();
void showUplink();     // scan
void showUplinkEdit(const char *ssid = nullptr, bool open = false);  // nullptr = enter everything by hand
void showWifi();
void showQr();
void showDevices();
void showPorts();
void showMore();
void showReservations();
void showAbout();
void showVpn();
void showVpnFiles();   // WireGuard files on the SD card
void showVpnOffer();   // Cloudflare's terms
void showVpnLogin();   // login page of the uplink
std::string vpnText(lv_color_t &color);  // one line with the state
void showConflict();   // uplink and own network use the same addresses
}
