# t-router: WLAN-NAT-Router für das T-Deck – Design

Stand: 2026-12-20 · Status: freigegeben

## Ziel und Warum

t-router macht aus dem LilyGO T-Deck / T-Deck Plus einen WLAN-Router: Das Gerät verbindet sich mit einem vorhandenen
WLAN und spannt ein eigenes auf. Vorbild ist [esp32_nat_router](https://github.com/martin-ger/esp32_nat_router). Dieser
wird per Browser oder Konsole bedient, t-router dagegen vollständig am T-Deck, mit Display, Tastatur, Trackball und
Touch. Es läuft als Slot von T-Boot und wird ein öffentliches Repository.

## Vorgaben

- Öffentliches Repo: Jede übernommene Datei hat eine klare Lizenz, alles andere wird neu geschrieben.
- Display und Tastatur werden benutzt; alles ist am T-Deck einstellbar. Kein PC und kein Browser nötig.
- Reines ESP-IDF 5.5, ohne Arduino.
- Läuft unter dem vorhandenen T-Boot (0.3.0, Layout 2) ohne Änderung an T-Boot.

## Nicht-Ziele und Anti-Ziele

- **Nicht-Ziele:** Weboberfläche, eigenes OTA-Update, MQTT, MCP, OLED, LED, Ethernet, Bluetooth, LoRa, IPv6.
- **Anti-Ziele:**
  - den anderen Slot, T-Boot oder den gemeinsamen NVS beschädigen
  - ab Werk ein offenes WLAN aufspannen
  - Code ohne Lizenz im Repo

## Ansätze

- **A – reines ESP-IDF 5.5, Router-Module aus dem MIT-Schwesterprojekt (gewählt):** Module passen fast unverändert;
  WLAN-Puffer, lwIP und Durchsatz sind einstellbar. Dafür neue Treiber für Display und Eingabe.
- **B – Arduino 3.3:** vorhandener Anzeigecode passt eher, aber die Netzwerkbibliotheken sind vorkompiliert. Feste IPs
  und WLAN-Puffer wären nur über Umwege zu ändern.
- **C – Fork von esp32_nat_router:** verworfen, das Projekt hat keine Gesamtlizenz.

## Umfang

| Version | Inhalt |
|---|---|
| 0.1 | Uplink mit Suche, eigenes WLAN, NAT, Geräteliste, feste IPs, Portweiterleitung, Status |
| 0.2 | Firewall, WireGuard, WPA2-Enterprise, Paketmitschnitt, Syslog, SSH-Konsole |

Dieses Dokument beschreibt 0.1. Für 0.2 folgt ein eigener Entwurf; jede 0.2-Funktion ist am Gerät einstellbar.

## Herkunft des Codes

Quelle der MIT-Teile ist [esp32_ethernet_router](https://github.com/martin-ger/esp32_ethernet_router), Commit
`f9d4d3d`. Aus `esp32_nat_router` wird nichts kopiert, auch keine einzeln markierten Dateien.

| Teil | Herkunft | Lizenz | Arbeit |
|---|---|---|---|
| Portweiterleitung (`portmap`) | esp32_ethernet_router | MIT | anpassen |
| Reservierungen (`dhcp_manager`) | esp32_ethernet_router | MIT | anpassen |
| Paket-Hooks, Zähler (`netif_hooks`) | esp32_ethernet_router | MIT | Ethernet-Seite auf SoftAP umstellen, kürzen |
| DHCP-Server | esp32_ethernet_router (Espressif) | Apache-2.0 | Abhängigkeit von `cmd_router` entfernen |
| T-Boot-Anbindung (`TBootApi`) | t-boot | MIT | `TBootKbLight.h` nutzt Arduino `Wire`, auf `i2c_master` umschreiben |
| Anzeige, Eingabe, Ruhezustand, Seiten | t-ssh | MIT | von Arduino auf ESP-IDF umschreiben |
| LVGL 9.2 | Komponente `lvgl/lvgl` | MIT | – |
| Router-Kern, Einstellungen, Router-Seiten, USB-Konsole | – | MIT | neu |

`t-nes` ist GPL-3.0 und dient deshalb **nicht** als Quelle. Das Repo steht unter MIT. `THIRD_PARTY.md` nennt Herkunft,
Commit, Lizenz und Änderungen; die Lizenztexte liegen in `licenses/`. Vorhandene Urhebervermerke bleiben erhalten.

## Bedienung

Die Oberfläche ist englisch, wie bei T-Boot und t-SSH. Trackball bewegt den Fokus, Klick löst aus, Touch geht überall.
Jede Unterseite hat oben links **Back**.

Startseite (320x240):

```
+----------------------------------------------+
| t-router                        12:41   87%  |
|----------------------------------------------|
| Uplink   HotelGuest            -58 dBm       |
|          10.0.12.87            connected     |
| My WiFi  T-Deck-4F2A           3 devices     |
|          192.168.4.1           channel 6     |
| Traffic  down 4.2 Mbit/s   up 0.6 Mbit/s     |
|          412.0 MB          38.1 MB           |
|----------------------------------------------|
| [Uplink] [My WiFi] [Devices] [Ports] [More]  |
+----------------------------------------------+
```

| Seite | Inhalt |
|---|---|
| Uplink | Suche mit Signalstärke, Passwort, verborgenes Netz von Hand, DHCP oder feste IP, "Use T-Boot WiFi" |
| My WiFi | an/aus, Name, Passwort, Sicherheit (WPA2, WPA2/WPA3), verborgen, Router-IP, QR-Code zum Verbinden |
| Devices | verbundene Geräte mit Name, IP, MAC, Datenmenge; Auswahl öffnet "Fixed IP" und "Forward port" |
| Ports | Liste; Anlegen mit TCP/UDP, äußerem Port, Gerät, innerem Port |
| More | Ländercode, DNS, Reservierungen, Info und Lizenzen, Reset settings, Back to T-Boot |

```
+----------------------------------------------+
| < Back              New port forward         |
|----------------------------------------------|
| Protocol     [TCP v]                         |
| Outer port   [8080     ]                     |
| Device       [raspi  192.168.4.10 v]         |
| Inner port   [80       ]                     |
|                        [Cancel]  [Save]      |
+----------------------------------------------+
```

Änderungen gelten sofort, ohne Neustart. Trennt eine Änderung verbundene Geräte, steht das vor dem Speichern da.

## Verhalten

**Erster Start:** Name `T-Deck-XXXX` (Ende der MAC), WPA2 mit zufälligem Passwort aus 12 gut lesbaren Zeichen. Beides
erscheint mit QR-Code unter "My WiFi". Als Uplink dienen die in T-Boot gespeicherten WLAN-Daten (`tboot_wifi`, nur
lesen), falls vorhanden, sonst öffnet sich die Suche.

**Funk:** Uplink und eigenes WLAN teilen sich ein Funkmodul und damit den Kanal. Der Kanal folgt immer dem Uplink. Das
T-Deck kann nur 2,4 GHz. WLAN-Stromsparen ist aus.

**Uplink weg:** Das eigene WLAN bleibt an. Neue Versuche kommen nach 2, 5, 10 und danach alle 30 Sekunden, weil jede
Suche den Funk kurz vom eigenen WLAN abzieht. Die Startseite nennt den Grund: falsches Passwort, Netz nicht gefunden
oder keine IP.

**Gleiches Subnetz:** Liegt das Uplink-Netz im selben Bereich wie das eigene, funktioniert NAT nicht. t-router erkennt
das, sobald die IP da ist, und bietet einen freien Bereich an (192.168.4.x, dann 192.168.44.x, dann 10.44.0.x).
Reservierungen und Weiterleitungen ziehen mit um, die letzte Stelle bleibt.

**DNS:** Geräte bekommen den Router selbst als DNS-Server. Er reicht UDP-Anfragen an den DNS-Server des Uplinks oder einen
von Hand gesetzten weiter. So stimmt die Adresse auch nach einem Wechsel des Uplinks, ohne dass Geräte neu verbinden.

**Portweiterleitung:** braucht ein Ziel mit fester IP. Hat das gewählte Gerät keine, legt t-router die Reservierung mit
an und sagt das. Bekommt der Uplink eine neue IP, werden alle Einträge neu gesetzt.

**Ruhezustand:** Nach T-Boots Ruhezeit geht nur die Anzeige aus; der Router läuft weiter. Wecken nur per Trackball-Klick,
wie in t-SSH. Das gilt auch mit der originalen Tastatur-Firmware; nur das Tastaturlicht braucht T-Keyboard.

**Grenzen:** bis zu 8 Geräte, 10 Reservierungen, 32 Weiterleitungen (Standardwert von lwIP).

## Zusammenspiel mit T-Boot

- **Image:** reines App-Image unter 5 MB, App-Deskriptor `t-router <version>`. Offsets nur aus der Partitionstabelle.
- **NVS:** alle eigenen Daten im Namensraum `nvs_slotN` (`tbootNvsNamespace()`), damit T-Boots "clear data" greift. Aus
  dem fest vergebenen `esp32_nat` der Module wird dieser Namensraum.
- **NVS-Fehler:** `nvs_flash_erase()` kommt im Code nicht vor. Ist der NVS unlesbar oder voll, läuft t-router mit
  Standardwerten weiter und zeigt den Fehler an. "Reset settings" löscht nur den eigenen Namensraum.
- **Andere Partitionen:** t-router schreibt weder `ota_x` noch `spiffs` oder `storage`.
- **Zurück:** "Back to T-Boot" ruft `tbootReturnToLauncher()` auf; Aus- und Einschalten geht immer.
- **Trackball-Klick (GPIO0):** nur Bedienung. Einen Werksreset per Taste gibt es nicht.
- **Eigenständig:** `partitions_standalone.csv` für `idf.py flash` ohne T-Boot, wie bei t-SSH.

## Aufbau

```
main/                 Start, Verdrahtung der Teile
components/
  router_core/        WLAN (STA + AP), Verbindungsautomat, Subnetzprüfung, NAT; API für die Oberfläche
  router_logic/       hardwarefreie Logik: Prüfung von IP/Port/SSID, Subnetzwahl, Wartezeiten, Zähler, QR-Text
  settings/           Einstellungen im NVS, einzige Stelle mit nvs_*
  router_tables/ dhcpserver/   übernommene Module (portmap, dhcp_manager); netif_hooks liegt in router_core
  tdeck_hw/           ST7789 (esp_lcd), GT911, Tastatur, Trackball, Akku, Ruhezustand
  tboot_api/          Anbindung an T-Boot
  ui/                 LVGL-Seiten
  debug_console/      USB: Protokoll, Screenshot, Fernbedienung für Tests und Wiki-Bilder
test/host/            Tests für router_logic auf dem PC
scripts/              Build, Release, Screenshot
licenses/ THIRD_PARTY.md
```

- **Trennung:** Die Oberfläche ruft nur die API von `router_core` auf und bekommt Zustände als Kopie. WLAN-Ereignisse
  fassen LVGL nie direkt an. So kommt in 0.2 die SSH-Konsole ohne Umbau dazu.
- **Aufgaben:** WLAN und lwIP auf Kern 0, LVGL und Eingabe auf Kern 1.
- **Speicher:** WLAN- und lwIP-Puffer im internen RAM, LVGL-Objekte im PSRAM (8 MB, Octal).
- **Busse:** `PIN_POWER_ON` (GPIO10) zuerst einschalten; SD- und LoRa-CS bleiben HIGH. Pins wie in t-SSH.

## Sicherheit

- Das eigene WLAN hat immer ein Passwort (mindestens 8 Zeichen); "offen" gibt es nicht.
- Passwörter liegen unverschlüsselt im Flash, wie bei T-Boot und t-SSH. Das steht im README.
- Die USB-Konsole gibt keine Passwörter aus. Vor einer Veröffentlichung von Screenshots SSID und IP schwärzen.
- t-router selbst öffnet in 0.1 auf beiden Seiten keine Dienste außer DHCP und DNS im eigenen WLAN.

## Prüfung

**Auf dem PC:** Subnetzwahl und Umzug, Wartezeiten, Eingabeprüfung, Zählerdifferenzen, QR-Text mit Sonderzeichen,
Laden beschädigter Einstellungen. Ein Skript prüft zudem, dass `nvs_flash_erase` und OTA-Schreibfunktionen nicht im
eigenen Code stehen.

**Auf dem T-Deck Plus, 0.1 ist fertig, wenn:**

1. Start aus Slot 1 und Slot 2 gelingt und "Back to T-Boot" funktioniert; der andere Slot ist byteweise unverändert.
2. ein Handy per QR-Code verbunden ist und ins Internet kommt.
3. iperf3 durch den Router mindestens 10 Mbit/s schafft, gemessen bei gutem Empfang.
4. feste IP und Portweiterleitung einen Neustart und eine neue Uplink-IP überstehen.
5. nach einem Ausfall des Uplinks die Verbindung von selbst zurückkommt und das eigene WLAN sichtbar bleibt.
6. der Umzug bei gleichem Subnetz funktioniert.
7. ein Dauerlauf von 12 Stunden mit Last ohne Neustart und ohne stetig sinkenden freien Speicher durchläuft.
8. alle Seiten nur mit Trackball und Tastatur und auch nur mit Touch bedienbar sind (Text immer per Tastatur).

Vor jedem Flashen wird nachgefragt, welcher Slot frei ist.

## Veröffentlichung

README, Wiki und Changelog auf Englisch, Entwürfe auf Deutsch. GitHub `steitec/t-router`, dazu der NAS-Remote `nas`.
Die Veröffentlichung, der Katalogeintrag und der erste Push erfolgen erst nach ausdrücklicher Freigabe. Vorher läuft
eine Prüfung auf fehlende Lizenzvermerke und private Daten. Das README verweist auf beide Projekte des Vorbilds.

## Offen für die Umsetzung

- genaue ESP-IDF-Version 5.5.x und Puffergrößen, nach Messung
- Aussehen im Detail; Grundlage sind Farben und Elemente von t-SSH
- ob der QR-Code auf hellem oder dunklem Grund besser lesbar ist
