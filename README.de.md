> **Sprache / Language:** **[🇬🇧 English](README.md)** | **🇩🇪 Deutsch**

# Swentibold EuroAir — ESPHome- & Home-Assistant-Integration

Lokale **ESPHome**- und **Home-Assistant**-Integration für zentrale **Swentibold EuroAir** Wohnraumlüftungsanlagen mit Wärmerückgewinnung (KWL / WRG) direkt über die vorhandene **`SK1`-RS-485-Klemme** — **ohne Cloud, ohne optionales BMS-/Komfort-Erweiterungsmodul und ohne physisches Wandbedienteil**.

In Kombination mit einer optionalen smarten Steckdose (z. B. Shelly Plug S) am 230-V-Netzkabel der Lüftungsanlage sowie CO₂- und Luftfeuchtigkeitssensoren in den Wohnräumen ermöglicht dieses Setup eine echte **0-W-Standby-Bedarfssteuerung** mit dynamischer 3-Stufen-Lüfterregelung, Kälte- und Nachtruhe-Sperren, Filterlaufzeit- und Druckwächter-Überwachung sowie einem **Home-Assistant-Dashboard** in Echtzeit mit animiertem SVG-Tachometer und Ursachen-Analyse.

![Home Assistant Hausklima- & Lüftungs-Dashboard](docs/images/dashboard-preview.png)

---

## Funktionen (Features)

- **Direkte 3-Stufen-Lüftersteuerung (`Stufe 1`, `Stufe 2`, `Stufe 3`)** über Modbus Holding Register `0x008D` mit Write-Hold-Schutz gegen Master-Echo-Überschreibungen.
- **Live-Telemetrie der Anlage:**
  - **Ablufttemperatur** (`0x009D`, Innenluft vor dem Wärmetauscher)
  - **Fortluft-/Außentemperatur** (`0x00B3`, Luft nach dem Wärmetauscher)
  - **Interne Geräte-Uhrzeit (RTC)** (`0x00F2–0x00F7`)
  - **Klartext-Fehler- und Statusdecoder** (`Ft`, `Fa`, `Et`, `Ea`, `oO` Frostschutz, `-t-`, `EP`, `E1–E5`)
- **Sommerklappen-Steuerung (`P41` & manuelles `"ByPs"`):**
  - Lesen/Schreiben der automatischen Bypass-Öffnungstemperatur **`P41` (`15.0–30.0 °C`)** über `0x0090`.
  - Übergabe eines echten Home-Assistant-Raumtemperatursensors in Register **`0x0085`**, sodass die Anlage die Sommerklappe anhand der tatsächlichen Wohnraumtemperatur regelt.
  - Umschalten der **manuellen Sommerklappe (`"ByPs"`)** über die per Reverse-Engineering ermittelte, nicht-blockierende Menü-Zustandsmaschine (`0x008C` + `0x00B5`).
- **Urlaubs- / Nachtbetrieb (`Coil 0x0001`):** Schaltet die Anlage in den leisen Nachtbetrieb (`Stufe 1`, bestätigt über Status-Bit `0x0004` in `0x00BD`) und stellt beim Ausschalten die vorherige Tagesstufe wieder her.
- **Duale Filterüberwachung & Ein-Klick-Hardware-Reset:**
  - Persistenter ESP32-NVS-Betriebsstundenzähler (zählt **tatsächlich eingeschaltete Lüftungsstunden** auf dem RS-485-Bus) mit einstellbarem Wechselintervall in Wochen.
  - Erkennt Hardware-Filter- und Differenzdruckwächter-Alarme (`"Ft"` Zuluftfilter / `"Fa"` Abluftfilter).
  - Ein einziger **Filterzähler-Reset**-Button setzt **sowohl** den Home-Assistant-Countdown als auch den internen `"Filt"`-Timer der EuroAir-Basisplatine über RS-485 zurück.
- **Bedarfsgeführte Home-Assistant-Automation & Dashboard:**
  - Schaltet die Lüftungsanlage über eine smarte Steckdose **komplett stromlos (`0 W`)**, sobald CO₂ und Luftfeuchtigkeit in allen Räumen gut sind, und regelt bei steigender Belastung mit Hysterese über `Stufe 1 → Stufe 2 → Stufe 3`.
  - Sperrt `Stufe 3` strikt unter **`10,0 °C` Außentemperatur** sowie während der **Nachtruhe (`23:00–06:00 Uhr`)** und vergleicht die **absolute Innen- vs. Außenluftfeuchtigkeit (`g/m³`)**, damit im Sommer keine schwüle Außenluft angesaugt wird.

---

## Hardware-Architektur: Warum Modbus-*Slave*-Modus?

Viele Swentibold-EuroAir-Anlagen (in Deutschland häufig auch über *Selfio* vertrieben) besitzen ab Werk:
- **Basisplatine `967.280001`** (VDH Products PCB `053191W2_T`, Firmware `P95 = 1.24`)
- **Bypass-Platine `967.280003`** (VDH Products PCB `053487W2_T`)
- **3-stelliges LED-Servicedisplay oben `967.280006`**
- **Differenzdruckwächter (`DP-LA` / `DP-BLA`)** an `SK4`

Obwohl neuere Swentibold-BMS-Modbus-Handbücher eine RS-485-Slave-Klemme `SK10` erwähnen, **existiert `SK10` ausschließlich auf der optionalen Komfort-Erweiterungsplatine (`967.280004`)**. Bei der Standard-Hardware (Basis- + Bypass-Platine, Firmware `1.24`) ist Klemme **`SK1`** auf der Basisplatine fest als **Modbus-RTU-Master (`9600 8N1`)** programmiert, der ein **Carel `th-Tune` (`DE303-6`)** Raumbediengerät unter **Slave-ID `0x01`** abfragt (selbst wenn Parameter `P90 = 1` gesetzt ist).

Statt gegen die Firmware zu arbeiten, **emuliert der ESP32 das Carel-`th-Tune`-Raumbediengerät als Modbus-Slave `0x01`** an `SK1` (inklusive des obligatorischen 17-Byte-`FC 0x11`-Device-ID-Handshakes und des proprietären 13-Byte-`FC 0x0A`-Heartbeats). Das physische Wandbedienteil kann komplett abgeklemmt bleiben.

| Übersicht Elektronikfach (`SK1`- & `SK6`-Leiste unten) | Detail Basisplatine (`053191W2_T`) & Bypass-Platine (`053487W2_T`) |
| :---: | :---: |
| ![Swentibold EuroAir Elektronikfach Übersicht](docs/images/euroair-electronics-overview.jpg) | ![Swentibold EuroAir Platinen und SK1 Detail](docs/images/euroair-pcbs-sk1-detail.jpg) |

---

## Stückliste (BOM)

| Komponente | Zweck | Hinweise |
| :--- | :--- | :--- |
| **ESP32 DevKit V1** (`esp32dev`) | Führt ESPHome & Carel-`th-Tune`-Modbus-RTU-Slave-Treiber aus | Nutzt Hardware-`UART1` an `GPIO16` / `GPIO17` |
| **RS-485-zu-TTL-Konverter (`3,3 V`)** | Verbindet ESP32-UART mit dem `SK1`-RS-485-Bus der EuroAir | Modul mit automatischer Flussrichtung empfohlen (manueller `DE/RE`-Pin ebenfalls unterstützt) |
| **5-V-USB-Netzteil** | Versorgt den ESP32 dauerhaft (`24/7`) | An einer **ungeschalteten** Steckdose betreiben, damit der ESP32 auch bei abgeschalteter Lüftung online bleibt |
| **Smarte Steckdose mit Leistungsmessung** *(optional)* | Schaltet die 230-V-Versorgung der EuroAir (`0 W` Standby) | z. B. Shelly Plug S Gen3 (`switch.ventilation_power` + `sensor.ventilation_power_watts`) |
| **Raum-CO₂- / Temp.- / Feuchtesensoren** *(optional)* | Steuern die bedarfsgeführte Stufenautomatik | z. B. Netatmo, Sensirion SCD4x, Aranet4, AirGradient |

---

## Verkabelung

> [!CAUTION]
> - **Vor dem Öffnen des Elektronikfachs oder Berühren der Klemmen unbedingt den 230-V-Netzstecker der EuroAir ziehen!**
> - **Schließe `SK1` Pin 1 (`+24V`) NICHT** an den ESP32 oder das RS-485-TTL-Modul an! Pin 1 bleibt unbeschaltet und isoliert. Versorge den ESP32 ausschließlich über sein eigenes externes 5-V-USB-Netzteil und verbinde nur die Signalmasse **`GND` (`SK1` Pin 4)**.
> - Lasse die werkseitige Drahtbrücke zwischen **`SK6` Pin 4 und 5** unbedingt bestehen (bei `P55 = 0` schaltet das Entfernen dieser Brücke die Lüfter ab).

### System- & Anschlussschema

```mermaid
flowchart LR
  subgraph Mains["230-V-Steckdosen"]
    AlwaysOn["Dauerstrom-Steckdose"] --> USB["5-V-USB-Netzteil"]
    AlwaysOn --> Plug["Smarte Steckdose (Shelly)"]
  end

  USB -->|"5 V USB"| ESP["ESP32 DevKit V1<br/>(ESPHome Slave 0x01)"]
  Plug -->|"Geschaltete 230 V"| EuroAir["Swentibold EuroAir<br/>Basisplatine 053191W2_T"]

  ESP <-->|"3V3 / GND<br/>GPIO17 TX / GPIO16 RX"| RS485["RS-485-zu-TTL<br/>(Auto-Direction)"]
  RS485 <-->|"A / B / GND"| SK1["Klemme SK1<br/>(Pin 3 A, Pin 2 B, Pin 4 GND)"]
  SK1 --- EuroAir
```

### Pinbelegung

| EuroAir-Klemme `SK1` | Werkseitige Aderfarbe | RS-485-zu-TTL-Modul | ESP32 DevKit V1 |
| :--- | :--- | :--- | :--- |
| **Pin 1 (`+24V`)** | Braun | *Nicht anschließen!* | *Nicht anschließen!* |
| **Pin 2 (`B`)** | Weiß | **`B` (`D-`)** | — |
| **Pin 3 (`A`)** | Grün | **`A` (`D+`)** | — |
| **Pin 4 (`GND`)** | Gelb | **`GND`** (RS-485-Seite) | **`GND`** (über Modul-Masse) |
| — | — | **`VCC`** | **`3V3`** |
| — | — | **`TXD` / `RO`** (Modul → ESP) | **`GPIO16` (`RX`)** |
| — | — | **`RXD` / `DI`** (ESP → Modul) | **`GPIO17` (`TX`)** |

*(Hinweis: Bei einigen günstigen RS-485-Modulen ist die `TXD`/`RXD`-Beschriftung bezogen auf den Mikrocontroller vertauscht. Falls im ESPHome-Log 15 Sekunden nach dem Einschalten der EuroAir `Bus status: FC11=0 FC03=0` steht, einfach `GPIO16` und `GPIO17` — oder `A` und `B` — tauschen.)*

---

## Repository-Struktur

```text
swentibold-euroair-esphome/
├── README.md                                  # Englische Dokumentation
├── README.de.md                               # Deutsche Dokumentation
├── LICENSE
├── esphome/
│   ├── swentibold-euroair.yaml                # ESPHome-Konfiguration (ESP-IDF-Framework)
│   ├── euroair_slave.h                        # C++ Carel th-Tune Modbus-RTU-Slave-Treiber
│   └── secrets.yaml.example                   # Vorlage für WLAN-, OTA- & API-Schlüssel
├── homeassistant/
│   ├── automations/
│   │   ├── room_temperature_sync.yaml         # Übergibt Raumtemperatur an Register 0x0085
│   │   └── demand_controlled_ventilation.yaml # CO2/Feuchte-Hysterese + 0W-Plug + Stufe-3-Sperren
│   └── dashboards/
│       └── home_climate_dashboard.yaml        # 3-Spalten-Sections-Dashboard mit animiertem SVG-Tacho
└── docs/
    ├── modbus_protocol.md                     # Vollständige Reverse-Engineering-Protokolldoku (EN)
    └── images/
        ├── dashboard-preview.png
        ├── euroair-electronics-overview.jpg
        └── euroair-pcbs-sk1-detail.jpg
```

---

## Installation & Einrichtung

### 1. EuroAir-Parameter prüfen (einmalig)
Halte am 3-stelligen LED-Display oben auf der EuroAir die Taste `MODE` für 5 Sekunden gedrückt, wähle **Menü 4** (Standard-Installateurcode `312`) und prüfe:
- **`P40 = 1`** (sofern eine Sommer-Bypass-Klappe verbaut ist)
- **`P55 = 0`** (Standard-Öffnerkontakt an `SK6` 4+5)

### 2. ESPHome flashen
1. Kopiere [`esphome/swentibold-euroair.yaml`](esphome/swentibold-euroair.yaml) und [`esphome/euroair_slave.h`](esphome/euroair_slave.h) in dein ESPHome-Konfigurationsverzeichnis.
2. Ergänze die Schlüssel aus [`esphome/secrets.yaml.example`](esphome/secrets.yaml.example) in deiner `secrets.yaml` (einen `api_encryption_key` erzeugst du z. B. mit `openssl rand -base64 32`).
3. Kompiliere und flashe das Projekt auf deinen ESP32.
4. Schalte die EuroAir ein und prüfe das ESPHome-Log. Nach wenigen Sekunden erscheinen:
   - `FC11=1` und `CRC_Err=0` in der periodischen `Bus status:`-Zeile
   - Live-Werte für **Ablufttemperatur**, **Fortluft-/Außentemperatur** und **Geräte-Uhrzeit**.
5. Füge das automatisch erkannte Gerät `Swentibold EuroAir` in Home Assistant unter **Einstellungen → Geräte & Dienste → ESPHome** hinzu.

### 3. Home-Assistant-Automationen einrichten
Erstelle vorab ein manuelles Home-Assistant-Backup (**Einstellungen → System → Backups**) und füge die Automationen über **Einstellungen → Automationen & Szenen → Automation erstellen → `⋮` → Als YAML bearbeiten** ein:

1. **[`room_temperature_sync.yaml`](homeassistant/automations/room_temperature_sync.yaml):** Schreibt kontinuierlich deine reale Wohnraumtemperatur in Register `0x0085`, damit die automatische `P41`-Sommerklappensteuerung ohne Wandthermostat präzise arbeitet.
2. **[`demand_controlled_ventilation.yaml`](homeassistant/automations/demand_controlled_ventilation.yaml):** Implementiert eine 4-stufige Hysterese-Regelung:

| Stufe | Einschalt- / Hochschaltschwelle | Herunterschalt- / Ausschaltschwelle | Hinweise & Sperren |
| :--- | :--- | :--- | :--- |
| **AUS (`0 W`)** | — | **CO₂ < 780 ppm** UND **r.F. < 54 %** | Erzwingt **15 min Mindestlaufzeit** vor dem Abschalten |
| **Stufe 1** | **CO₂ ≥ 950 ppm** ODER **r.F. ≥ 58 %*** | Läuft bis `< 780 ppm` & `< 54 %` | Leise Grundlüftung; erneute Stufensetzung 12 s nach Einschalten |
| **Stufe 2** | **CO₂ ≥ 1150 ppm** ODER **r.F. ≥ 63 %*** | Hält bis `< 1000 ppm` & `< 59 %` | Zugleich Maximalstufe, wenn Stufe 3 gesperrt ist |
| **Stufe 3** | **CO₂ ≥ 1500 ppm** ODER **r.F. ≥ 70 %*** | Hält bis `< 1300 ppm` & `< 65 %` | **Gesperrt bei Außentemperatur < 10,0 °C ODER 23:00–06:00 Uhr** |

*\*Feuchtebedarf löst nur aus, wenn die absolute Innenluftfeuchtigkeit mindestens `1,0 g/m³` über der absoluten Außenluftfeuchtigkeit liegt.*

#### Entitäts-Zuordnung (Platzhalter anpassen)
Ersetze in den Automations- und Dashboard-YAMLs folgende Platzhalter durch deine eigenen Home-Assistant-Entitäten:

| Platzhalter-Entity-ID | Beschreibung |
| :--- | :--- |
| `switch.ventilation_power` | Smarte Steckdose für die 230-V-Versorgung der EuroAir |
| `sensor.ventilation_power_watts` | Aktuelle Leistungsaufnahme (`W`) der smarten Steckdose |
| `sensor.office_carbon_dioxide` / `_humidity` / `_temperature` | Raum-1-Sensoren (CO₂, Feuchte, Temperatur) |
| `sensor.living_room_carbon_dioxide` / `_humidity` / `_temperature` | Raum-2-Sensoren (Temperatur wird zusätzlich an `0x0085` gesendet) |
| `sensor.bedroom_carbon_dioxide` / `_humidity` / `_temperature` | Raum-3-Sensoren (CO₂, Feuchte, Temperatur) |
| `sensor.outdoor_temperature` / `sensor.outdoor_humidity` | Außensensor (automatischer Fallback auf EuroAir-NTC `0x00B3`) |
| `sensor.outdoor_absolute_humidity` | Optionaler Sensor für die absolute Außenluftfeuchtigkeit (`g/m³`) |
| `sensor.time` | Integrierter `Time & Date`-Zeitsensor (`HH:MM`) für Live-Anzeigen im Dashboard |

### 4. Hausklima-Dashboard einrichten
1. Installiere **[`custom:button-card`](https://github.com/custom-cards/button-card)** über HACS / den Home Assistant Marketplace (alle übrigen Karten nutzen eingebaute Standardkarten: `Sections`, `Tile`, `Gauge`, `History-Graph`).
2. Stelle sicher, dass `sensor.time` aktiv ist (Standard-Integration `Time & Date`), damit Nachtruhe-Badges und Laufzeit-Countdowns jede Minute aktualisiert werden.
3. Öffne **Einstellungen → Dashboards → Dashboard hinzufügen → Neues Dashboard von Grund auf**, öffne es, klicke auf **Bearbeiten (Stift) → `⋮` → Raw-Konfigurationseditor** und füge [`homeassistant/dashboards/home_climate_dashboard.yaml`](homeassistant/dashboards/home_climate_dashboard.yaml) ein.

---

## Protokoll-Dokumentation

Alle Details zum per Reverse-Engineering ermittelten RS-485-Bus-Framing, dem Carel-`th-Tune`-Handshake, dem proprietären `FC 0x0A`-Heartbeat, sämtlichen Registeradressen sowie dem virtuellen Menü-Protokoll (`0x008C` + `0x00B5`) findest du in **[`docs/modbus_protocol.md`](docs/modbus_protocol.md)** *(auf Englisch)*.

---

## Haftungsausschluss & Lizenz

Dies ist ein unabhängiges Community-Projekt und steht in keiner Verbindung zu Swentibold, VDH Products oder Carel. Arbeiten in der Nähe von Netzspannung bergen Lebensgefahr durch elektrischen Schlag — Umbau und Betrieb erfolgen vollständig auf eigene Gefahr.

Veröffentlicht unter der [MIT-Lizenz](LICENSE).
