# t-router 0.2: VPN ohne Konto und mehr Privatsphäre

Datum: 2026-12-20 · Status: freigegeben am 2026-12-20

## Ziel

Wer t-router installiert hat, schützt sich in öffentlichen WLANs mit einem Klick: kostenloses VPN ohne Konto und ohne
Registrierung, danach automatisch. Der Betreiber des fremden WLANs sieht weder besuchte Adressen noch die Geräte hinter
t-router und erkennt das T-Deck nicht wieder.

**Nicht das Ziel:** Anonymität gegenüber Webseiten. Logins, Cookies und Browser verraten weiterhin, wer man ist. Das steht
auch im README und in der Oberfläche; dort heißt es "protected", nie "anonymous".

## Ergebnis des Versuchs (Branch `spike-warp`, wird nicht übernommen)

- Cloudflare WARP nimmt eine Anmeldung ohne Konto an, die sich offen als `t-router` ausgibt.
- Tunnel steht etwa 1 s nach dem WLAN; DNS und NAT für Geräte laufen hindurch; mit einem Handy bestätigt (`warp=on`).
- Download am T-Deck 6,4 Mbit/s mit, 16,7 Mbit/s ohne VPN (je eine Messung). Verschlüsselung allein etwa 24 Mbit/s.
- Freier interner Speicher unter Last mindestens 94 KB.
- Webseiten sehen mit VPN eine Cloudflare-Adresse statt der eigenen (fünf Dienste am T-Deck, dazu ein Handy).
- Ein Handy war nach einem Neustart des T-Decks unbemerkt in einem anderen Netz. Dagegen hilft keine Sperre; der Hinweis,
  den automatischen Netzwechsel am Handy auszuschalten, gehört ins README und auf die Seite VPN.

## Wege, die geprüft wurden

| Weg | Bewertung |
|---|---|
| **Cloudflare WARP, Anmeldung durch t-router** | gewählt: kein Konto, WireGuard, jedes Gerät hat eigene Schlüssel. Inoffiziell, kann jederzeit enden |
| Proton VPN Free | braucht ein Konto; geht über eine eigene WireGuard-Datei |
| Gemeinsame Zugangsdaten im Repo | Geräte mit demselben Schlüssel stören sich, Zugang öffentlich: verworfen |
| Riseup, VPN Gate | WireGuard nicht bestätigt bzw. unbekannte Betreiber: verworfen |

## Bedienung

**Erster Start und neuer Knopf "VPN":** "Free VPN by Cloudflare. No account needed." mit Hinweis auf die Bedingungen
(Adresse und QR-Code), Knöpfe *Accept and switch on* und *Not now*. Vorher geht keine Anfrage an Cloudflare.

**Seite VPN:** Zustand, Anbieter, Schalter *VPN*, Schalter *Block internet without VPN*, *Own WireGuard file*,
*Delete registration*.

**Startseite:** Zeile mit dem Zustand: grün "VPN on", gelb "VPN connecting, internet blocked", rot "UNPROTECTED".

**Netze:** Beim Uplink ein Schalter *Trusted network (no VPN)*. T-Boots WLAN gilt nicht automatisch als vertraut.

**Eigene Datei:** `.conf` von der SD-Karte wählen (Proton, FRITZ!Box, eigener Server). Nur IPv4, eine Gegenstelle. Nach dem
Einlesen kann die Datei gelöscht werden; t-router löscht sie nicht selbst.

## Verhalten

**Sperre (ab Werk an):** Solange das VPN gewünscht, aber nicht verbunden ist, verwirft t-router alles, was Geräte ins
Internet senden, und beantwortet keine DNS-Anfragen. Die Sperre gilt ab dem Start, vor dem ersten Paket. Erreichbar
bleiben t-router selbst und die anderen Geräte im eigenen WLAN.

**DNS** läuft durch den Tunnel (WARP: 1.1.1.1, eigene Datei: deren Server).

**Anmeldeseiten:** Nach dem Verbinden fragt t-router eine HTTP-Prüfadresse ab. Kommt statt der erwarteten Antwort eine
Umleitung, zeigt es "This WiFi wants a login" mit *Log in now*. Dann ist das Internet für höchstens 10 Minuten offen, rot
angezeigt mit Restzeit, und die Geräte nutzen den DNS-Server des Uplinks. Sobald die Prüfung gelingt, schließt die Sperre
und das VPN startet. Nie automatisch öffnen.

**Uhrzeit:** WireGuard und TLS brauchen sie. Ist NTP gesperrt, dient die Zeit aus der HTTP-Prüfung als Ersatz.

**Blockiertes WireGuard:** Bei WARP nacheinander die von Cloudflare genannten Ports versuchen (2408, 500, 1701, 4500). Geht
keiner, steht dort "This WiFi blocks the VPN"; die Sperre bleibt.

**Portweiterleitungen** funktionieren bei aktivem VPN nur aus dem Netz des Uplinks. Das steht auf der Seite Ports.

**Paketgröße:** MTU 1280 bei WARP, sonst aus der Datei; TCP-Segmente werden passend begrenzt (MSS).

## Privatsphäre im fremden WLAN

- **Zufällige MAC-Adresse** für den Uplink, je Netz eine eigene, gleichbleibende: aus einem Zufallswert des Geräts und dem
  Netznamen berechnet. So bleibt eine Anmeldung gültig, aber zwei Netze erkennen dasselbe Gerät nicht. In vertrauten Netzen
  und bei T-Boots WLAN die echte Adresse, damit feste Zuordnungen zu Hause weiter gelten.
- **Gerätename:** per DHCP wird kein Name mehr gesendet, in vertrauten Netzen `t-router`.
- **Anmeldung bei Cloudflare:** Modell `t-router` und der öffentliche Schlüssel, sonst nichts. Kein Nachahmen der App. Lehnt
  Cloudflare das ab, wird das angezeigt und nicht umgangen.

## Anbieterliste

`providers.json` im Repo mit Adressen, Ports, öffentlichem Schlüssel des Dienstes, Version der Schnittstelle und "abgeschaltet
mit Hinweistext". Keine Zugangsdaten.

- **Signiert (Ed25519).** Der geheime Schlüssel bleibt beim Projektinhaber und kommt nie ins Repo. Ohne gültige Signatur
  oder mit kleinerer Versionsnummer wird die Liste verworfen.
- Die Firmware enthält einen Stand und funktioniert ohne Abruf.
- Abruf höchstens einmal am Tag und nur durch das VPN, dazu wenn die Verbindung zum Anbieter dauerhaft scheitert, dann nur
  nach Nachfrage.
- Neue Arten von Diensten brauchen neue Firmware; die Liste ändert nur Daten.

## Änderungen beim Bau

- **Signatur ECDSA P-256 statt Ed25519:** ist in Mbed TLS schon enthalten (Ed25519 nicht) und entspricht dem Verfahren der
  T-Boot-Updates.
- **Vertrauen nur für Netze mit Passwort:** ein offenes Netz kann jeder unter demselben Namen nachstellen. Der Schalter steht
  auf der Seite VPN, bis zu vier Netze werden gemerkt.
- **Zweites Merkmal für "Tunnel tot":** 20 s lang gesendet, aber nichts Gültiges empfangen.
- **Kein Dauerlauf über 12 Stunden:** stattdessen vier Minuten über die Schlüsselerneuerung hinweg, Speicher gleichbleibend.
- **Prüfadresse:** mit Cloudflare-VPN `cp.cloudflare.com`, mit eigener Datei `connectivitycheck.gstatic.com`. Die Prüfung läuft
  nur, wenn der Tunnel nicht binnen 2 s steht.

## Aufbau

| Teil | Aufgabe |
|---|---|
| `components/esp_wireguard` | WireGuard für lwIP, BSD-3, aus `martin-ger/esp_wireguard_idf_5.5.x`; Änderungen markiert |
| `components/vpn` | Zustandsautomat, Tunnel, Anmeldung, Anbieterliste; API als Kopie des Zustands wie `router_core` |
| `components/router_logic` | ohne Hardware testbar: `.conf` lesen, Liste prüfen, MAC berechnen, Zustände der Sperre, MSS |
| `components/router_core` | Sperre in `netif_hooks`, Prüfung auf Anmeldeseite, MAC und Name des Uplinks |
| `components/settings` | Schlüssel und Anmeldung im Namensraum des Slots, unverschlüsselt wie die WLAN-Passwörter |

Schlüssel erscheinen weder im Protokoll noch in der USB-Konsole noch auf Screenshots.

## Prüfung

**Auf dem PC:** gültige und kaputte `.conf`-Dateien, Signatur und alte Versionen der Liste, MAC-Berechnung, jeder Übergang der
Sperre, MSS-Prüfsumme.

**Auf dem T-Deck, 0.2 ist fertig, wenn:**

1. ein Klick genügt und nach jedem Neustart das VPN von selbst läuft.
2. bei gewaltsam getrenntem Tunnel, beim Start und beim Netzwechsel kein Paket und keine DNS-Anfrage eines Geräts am Uplink
   sichtbar ist (am PC im Uplink-Netz mitgeschnitten).
3. eine nachgestellte Anmeldeseite erkannt wird, das Öffnen endet und danach die Sperre gilt.
4. eine eigene WireGuard-Datei funktioniert.
5. MAC-Adresse und Name in einem fremden Netz wie beschrieben aussehen.
6. der Download hinter t-router mindestens 5 Mbit/s erreicht.
7. ein Dauerlauf von 12 Stunden ohne Neustart und ohne sinkenden Speicher durchläuft.

## Reihenfolge

1. Tunnel, Sperre und Seite VPN · 2. Anmeldung mit einem Klick · 3. Anmeldeseiten · 4. MAC und Name · 5. eigene Datei ·
6. Anbieterliste. Nach jedem Schritt ist die Firmware benutzbar.

Firewall, WPA2-Enterprise, pcap, syslog und SSH-Konsole rücken auf 0.3.
