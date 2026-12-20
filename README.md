# t-router – WiFi router for the LilyGO T-Deck

[![Release](https://img.shields.io/github/v/release/steitec/t-router?sort=semver)](https://github.com/steitec/t-router/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/steitec/t-router/total)](https://github.com/steitec/t-router/releases)
[![License](https://img.shields.io/github/license/steitec/t-router)](LICENSE)
[![Hardware](https://img.shields.io/badge/hardware-LilyGO%20T--Deck%20%2F%20Plus-blue)](https://lilygo.cc/products/t-deck)
[![ESP32-S3](https://img.shields.io/badge/chip-ESP32--S3-orange)](https://www.espressif.com/en/products/socs/esp32-s3)
[![T-Boot catalog](https://img.shields.io/badge/T--Boot-in%20catalog-teal)](https://github.com/steitec/t-boot-catalog)
[![Wiki](https://img.shields.io/badge/docs-wiki-informational)](https://github.com/steitec/t-router/wiki)

**t-router** turns the **LilyGO T-Deck** and **T-Deck Plus** into a small WiFi router: it connects to an existing WiFi
(the *uplink*) and opens its own, with NAT in between. Everything is set up **on the T-Deck itself**, with display,
keyboard, trackball and touch. No PC and no browser needed. It runs as a slot of
**[T-Boot](https://github.com/steitec/t-boot)**, the dual-boot launcher for the T-Deck.

Use it to share one hotel or guest login with several devices, to put test devices into their own network, or to extend
a WiFi.

<p>
<img src="https://raw.githubusercontent.com/wiki/steitec/t-router/images/home.png" alt="Start screen" width="320">
<img src="https://raw.githubusercontent.com/wiki/steitec/t-router/images/qr.png" alt="QR code for phones" width="320">
</p>
<p>
<img src="https://raw.githubusercontent.com/wiki/steitec/t-router/images/uplink.png" alt="List of networks" width="320">
<img src="https://raw.githubusercontent.com/wiki/steitec/t-router/images/ports.png" alt="Port forwards" width="320">
</p>

**Documentation with more screenshots: [Wiki](https://github.com/steitec/t-router/wiki)** · [Changelog](CHANGELOG.md)

## Features

- **Uplink:** scan and choose, hidden networks by hand, WPA/WPA2/WPA3 or open, DHCP or fixed IP. Without any setup
  it uses the WiFi saved in T-Boot.
- **VPN for public WiFi:** free, without an account, on with one click. While it is not connected, devices get no internet
  (kill switch). Or use your own WireGuard file.
- **Own WiFi:** up to 8 devices, random password on the first start, **QR code** to connect a phone, WPA2 or WPA2/WPA3.
- **Devices:** who is connected, with name, address, signal and traffic.
- **Fixed IPs** (10) and **port forwards** (32, TCP and UDP).
- Reconnects by itself and says why the uplink is gone (password, not found, no address).
- Restarts by itself after a crash or hang; **More → About** shows the reason.
- Notices when both networks use the same addresses and offers to move its own.
- The display sleeps after T-Boot's sleep time, the router keeps running. A trackball click wakes it.

## Install

1. In T-Boot open the **online catalog** → Tools → *t-router (WiFi Router)* and choose a slot. This overwrites the
   firmware in that slot.
2. Start t-router from the T-Boot dashboard.

Without the catalog: copy `t-router-vX.Y.Z-app.bin` from a [release](https://github.com/steitec/t-router/releases) to the
SD card and install it in T-Boot: **SD** → file → slot. Or build it (see below) and write it into a slot over USB with
`scripts/flash_slot.sh 1` (or 2).

## Use

| Screen | What for |
|---|---|
| Start | state of uplink and own WiFi, traffic |
| **Uplink** | choose the network, *By hand* for hidden networks, *T-Boot WiFi* to use T-Boot's again |
| **WiFi** | name, password, router IP, WPA3, hidden name, on/off, QR code |
| **Devices** | choose a device to give it a fixed IP or forward a port to it |
| **Ports** | all port forwards; choose one to remove it |
| **More** | fixed IPs, DNS server, country, about, reset settings, back to T-Boot |

Roll the trackball to move, click to choose; Enter in a text field goes to the next one.

## VPN

A hotel or cafe can see which addresses your devices visit. With the VPN it sees only encrypted data to one server.

- **Free VPN:** **VPN** on the start screen → *Accept and switch on*. t-router registers itself at Cloudflare WARP, openly as
  `t-router`, with nothing but a new key. No account, no e-mail. Before you accept
  [Cloudflare's terms](https://www.cloudflare.com/application/terms/), nothing is sent to Cloudflare.
- **Kill switch:** devices get no internet and no DNS answers until the VPN is connected, also right after the start. Your own
  network stays reachable.
- **Login pages:** if the WiFi wants a login first, t-router says so. *Log in now* opens the internet for at most 10 minutes.
- **Own file:** a WireGuard `.conf` from the SD card (main folder or `/wireguard`): IPv4, one server, all traffic.
- **Trusted networks**, such as the one at home, can do without the VPN. Only networks with a password.
- In foreign networks t-router uses its own MAC address for each network and sends no device name.

What it does not do:

- It does **not make you anonymous**. Logins, cookies and the browser still tell websites who you are, and the VPN provider sees
  your address and which servers you use.
- It protects only devices that are connected to t-router. **Turn off automatic network switching on your phone**, otherwise it
  may change to mobile data or another WiFi unnoticed. Check at <https://www.cloudflare.com/cdn-cgi/trace>: `warp=on`.
- Cloudflare offers WARP for its own app. This way in is not official and may stop working at any time. t-router is not made or
  endorsed by Cloudflare. If it stops, the kill switch keeps the internet closed until you decide otherwise.
- The VPN costs speed, see below.

## Good to know

- The T-Deck has one 2.4 GHz radio for both networks. They share the channel and the speed; 5 GHz networks are not
  visible.
- A port forward needs a fixed IP. If the device has none, t-router creates it along with the forward.
- Passwords are stored **unencrypted** in the flash of the T-Deck, as in T-Boot.
- The own WiFi always has a password. Open networks are not offered.
- Networks with user name and password (WPA2-Enterprise) and IPv6 are not supported.
- Settings belong to the slot. T-Boot's "clear data" or *Reset settings* deletes them.

## Tested

On a T-Deck Plus under T-Boot 0.3.0, slot 1: start, uplink with T-Boot's WiFi, scan, wrong password, unknown network,
moving the own network, reconnecting, display sleep, reset, restart after a forced crash and hang, back to T-Boot.
With a phone: own WiFi by QR code and internet access. DHCP, fixed IPs, DNS, NAT and port forwards were tested with a
simulated device inside the firmware (`scripts/build.sh --test`); 30 to 40 Mbit/s UDP from there to a PC in the uplink
network.

VPN: with a phone, `warp=on` and 5.4 Mbit/s in a speed test. With the simulated device: no unencrypted packet and no DNS question
of it left the T-Deck at the start, while changing the network and with the tunnel cut (counted right before the WiFi driver);
login page played by a PC; own WireGuard server; trusted network; MAC address and DHCP name in a foreign network.

Not tested yet: the VPN in a real hotel or cafe, importing a WireGuard file from the SD card, WPA3, hidden networks, slot 2, battery operation, runs over many hours, operation without T-Boot.

## Build

[ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/get-started/) 5.5.4 in
`~/esp/esp-idf-v5.5.4` or `IDF_PATH`:

```bash
scripts/build.sh             # build/t-router.bin
scripts/check_rules.sh       # rules that protect T-Boot and the other slot
cmake -S test/host -B build-host && cmake --build build-host && ctest --test-dir build-host   # host tests
```

`idf.py flash` installs **standalone** with its own partition table. This replaces T-Boot and its slots.

Screenshots and remote control over USB: `scripts/trouter_serial.py shot out.png`, `scripts/trouter_serial.py cmd status`.

```
main/                      start
components/router_core/    uplink, own WiFi, NAT, DNS forwarding
components/router_logic/   logic without hardware (host tests)
components/router_tables/  fixed IPs, port forwards
components/dhcpserver/     DHCP server with fixed IPs
components/crash_log/      reason of the last crash
components/settings/       everything stored in NVS
components/tdeck_hw/       display, keyboard, trackball, touch, sleep
components/ui/             screens
components/vpn/            VPN: states, tunnel, registration, login pages, server list
components/esp_wireguard/  WireGuard for lwIP
test/                      host tests, simulated WiFi device
```

## License and credits

MIT, see [LICENSE](LICENSE). Inspired by [esp32_nat_router](https://github.com/martin-ger/esp32_nat_router); the DHCP,
port forwarding and counter code comes from its MIT licensed sister project
[esp32_ethernet_router](https://github.com/martin-ger/esp32_ethernet_router) by martin-ger. Details:
[THIRD_PARTY.md](THIRD_PARTY.md).
