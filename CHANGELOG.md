# Changelog

## 0.2.0 (not released yet)

- **VPN for public WiFi**, free and without an account: one click registers t-router at Cloudflare WARP, afterwards the VPN
  starts by itself
- **Kill switch**, on by default with the VPN: devices get no internet and no DNS answers while the VPN is not connected, from
  the first moment after the start
- **Login pages** of hotels and cafes are recognized. The internet opens for them only on request and for at most 10 minutes
- **Own WireGuard file** (`.conf`) from the SD card instead of the free VPN
- **Trusted networks** that need no VPN
- **Privacy in foreign networks:** an own MAC address for every network and no device name. Networks chosen on t-router that are
  not trusted see a new address once after the update
- Signed list of VPN servers in this repository, so that changes do not always need new firmware
- Start screen with the state of the VPN. The total traffic moved to the devices

## 0.1.0 (2026-12-20)

First version.

- Uplink: scan, password, networks entered by hand, fixed IP address, T-Boot's WiFi without any setup
- Own WiFi with random password, QR code, WPA2 or WPA2/WPA3, hidden name
- NAT, DNS forwarding, device list with traffic per device
- Fixed IPs and port forwards (TCP and UDP)
- Notices when uplink and own WiFi use the same addresses, and moves the own network
- Restarts by itself after a crash or hang and shows the reason under More > About
- Display sleeps with T-Boot's setting, the router keeps running
