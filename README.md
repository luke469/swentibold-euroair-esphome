> **Language / Sprache:** **🇬🇧 English** | **[🇩🇪 Deutsch](README.de.md)**

# Swentibold EuroAir — ESPHome & Home Assistant Integration

Local **ESPHome** and **Home Assistant** integration for **Swentibold EuroAir** central heat-recovery ventilation (MVHR / HRV) units via the onboard **`SK1` RS-485** terminal — **no cloud, no optional BMS expansion board, and no physical wall controller required**.

Combined with an optional smart plug (e.g., Shelly Plug S) on the ventilation unit's 230 V mains cord and room CO₂/humidity sensors, this setup enables true **0 W standby demand-controlled ventilation** with dynamic 3-stage fan control, winter cold-air and quiet-night lockouts, filter runtime & pressure-switch monitoring, and a real-time **Home Assistant dashboard** with an animated SVG speedometer and root-cause explanation engine.

![Home Assistant Home Climate & Ventilation Dashboard](docs/images/dashboard-preview.png)

---

## Features

- **Direct 3-Stage Fan Control (`Stage 1`, `Stage 2`, `Stage 3`)** via Modbus Holding Register `0x008D` with write-hold protection against Master echo overwrites.
- **Live Unit Telemetry:**
  - **Extract Air Temperature** (`0x009D`, indoor air entering the heat exchanger)
  - **Exhaust / Outdoor Air Temperature** (`0x00B3`, air leaving the heat exchanger)
  - **Internal Unit RTC Clock** (`0x00F2–0x00F7`)
  - **Clear-Text Hardware Fault & Status Decoder** (`Ft`, `Fa`, `Et`, `Ea`, `oO` frost protection, `-t-`, `EP`, `E1–E5`)
- **Summer Damper Control (`P41` & Manual `"ByPs"`):**
  - Read/write the automatic summer damper opening threshold **`P41` (`15.0–30.0 °C`)** via `0x0090`.
  - Feed a live Home Assistant room temperature sensor into **`0x0085`** so the unit regulates the damper against actual living-area temperature.
  - Toggle the **Manual Summer Damper (`"ByPs"`)** via the reverse-engineered non-blocking `0x008C` + `0x00B5` menu state machine.
- **Holiday / Night Mode (`Coil 0x0001`):** Switches the unit into quiet night operation (`Stage 1`, confirmed by status icon bit `0x0004` in `0x00BD`) and restores the previous daytime stage when turned off.
- **Dual Filter Monitoring & One-Click Hardware Reset:**
  - Persistent ESP32 NVS runtime counter (counts **actual powered ventilation hours** on the RS-485 bus) with adjustable interval in weeks.
  - Detects hardware filter & differential pressure-switch alarms (`"Ft"` supply filter / `"Fa"` extract filter).
  - Single **Reset Filter Counter** button resets **both** the Home Assistant countdown and the EuroAir base board's internal `"Filt"` timer over RS-485.
- **Demand-Controlled Home Assistant Automation & Dashboard:**
  - Automatically powers the ventilation unit **completely off (`0 W`)** via a smart plug when CO₂ and humidity are healthy across all rooms, and ramps through `Stage 1 → Stage 2 → Stage 3` with hysteresis as air load increases.
  - Strictly locks out `Stage 3` below **`10.0 °C` outdoor temperature** and during **quiet night hours (`23:00–06:00`)**, and compares **indoor vs. outdoor absolute humidity (`g/m³`)** to avoid pulling muggy summer air indoors.

---

## Hardware Architecture: Why Modbus *Slave* Mode?

Many Swentibold EuroAir units ship with:
- **Base Board `967.280001`** (VDH Products PCB `053191W2_T`, firmware `P95 = 1.24`)
- **Bypass Board `967.280003`** (VDH Products PCB `053487W2_T`)
- **Top 3-digit LED service display `967.280006`**
- **Differential pressure switches (`DP-LA` / `DP-BLA`)** on `SK4`

Although newer Swentibold BMS Modbus manuals mention an RS-485 slave port `SK10`, **`SK10` only exists on the optional Comfort Expansion Board (`967.280004`)**. On standard Base + Bypass hardware (firmware `1.24`), terminal **`SK1`** on the Base Board is permanently hardcoded as a **Modbus RTU Master (`9600 8N1`)** designed to poll a **Carel `th-Tune` (`DE303-6`)** wall room controller at **Slave ID `0x01`** (even if parameter `P90` is set to `1`).

Instead of fighting the firmware, the ESP32 **emulates the Carel `th-Tune` room controller as Modbus Slave `0x01`** on `SK1` (including the mandatory 17-byte `FC 0x11` device-ID handshake and the proprietary 13-byte `FC 0x0A` heartbeat). The physical wall controller can be completely disconnected.

| Electronics Bay Overview (`SK1` & `SK6` Strip at Bottom) | Base Board (`053191W2_T`) & Bypass Board (`053487W2_T`) Detail |
| :---: | :---: |
| ![Swentibold EuroAir Electronics Bay](docs/images/euroair-electronics-overview.jpg) | ![Swentibold EuroAir PCB and SK1 Detail](docs/images/euroair-pcbs-sk1-detail.jpg) |

---

## Bill of Materials (BOM)

| Component | Purpose | Notes |
| :--- | :--- | :--- |
| **ESP32 DevKit V1** (`esp32dev`) | Runs ESPHome & Carel `th-Tune` Modbus RTU slave driver | Uses hardware `UART1` on `GPIO16` / `GPIO17` |
| **RS-485 to TTL Converter (`3.3 V`)** | Interfaces ESP32 UART with EuroAir `SK1` RS-485 bus | Auto-direction module recommended (manual `DE/RE` pin also supported) |
| **5 V USB Power Supply** | Powers the ESP32 continuously (`24/7`) | Plugged into an **unswitched** outlet so ESP32 stays online when ventilation is off |
| **Smart Plug with Power Metering** *(optional)* | Switches 230 V mains of the EuroAir unit (`0 W` standby) | e.g., Shelly Plug S Gen3 (`switch.ventilation_power` + `sensor.ventilation_power_watts`) |
| **Room CO₂ / Temp / Humidity Sensors** *(optional)* | Drives demand-controlled stage automation | e.g., Netatmo, Sensirion SCD4x, Aranet4, AirGradient |

---

## Wiring

> [!CAUTION]
> - **Disconnect the EuroAir 230 V mains plug** before opening the electronics bay or touching any terminals.
> - **Do NOT connect `SK1` Pin 1 (`+24V`)** to the ESP32 or to the RS-485 TTL board! Leave Pin 1 disconnected and insulated. Power the ESP32 exclusively from its own external 5 V USB supply, sharing only signal **`GND` (`SK1` Pin 4)**.
> - Keep the factory wire jumper across **`SK6` Pins 4 and 5** intact (when `P55 = 0`, removing that bridge disables the fans).

### System & Pinout Diagram

```mermaid
flowchart LR
  subgraph Mains["230 V Wall Outlets"]
    AlwaysOn["Always-On Outlet"] --> USB["5 V USB Supply"]
    AlwaysOn --> Plug["Smart Plug (Shelly)"]
  end

  USB -->|"5 V USB"| ESP["ESP32 DevKit V1<br/>(ESPHome Slave 0x01)"]
  Plug -->|"Switched 230 V"| EuroAir["Swentibold EuroAir<br/>Base Board 053191W2_T"]

  ESP <-->|"3V3 / GND<br/>GPIO17 TX / GPIO16 RX"| RS485["RS-485 to TTL<br/>(Auto-Direction)"]
  RS485 <-->|"A / B / GND"| SK1["Terminal SK1<br/>(Pin 3 A, Pin 2 B, Pin 4 GND)"]
  SK1 --- EuroAir
```

### Pin Mapping Table

| EuroAir `SK1` Terminal | Factory Wire Label | RS-485 to TTL Module | ESP32 DevKit V1 |
| :--- | :--- | :--- | :--- |
| **Pin 1 (`+24V`)** | Brown (`braun`) | *Leave disconnected!* | *Leave disconnected!* |
| **Pin 2 (`B`)** | White (`weiß`) | **`B` (`D-`)** | — |
| **Pin 3 (`A`)** | Green (`grün`) | **`A` (`D+`)** | — |
| **Pin 4 (`GND`)** | Yellow (`gelb`) | **`GND`** (RS-485 side) | **`GND`** (via module ground) |
| — | — | **`VCC`** | **`3V3`** |
| — | — | **`TXD` / `RO`** (Module → ESP) | **`GPIO16` (`RX`)** |
| — | — | **`RXD` / `DI`** (ESP → Module) | **`GPIO17` (`TX`)** |

*(Note: Some inexpensive RS-485 boards swap their `TXD`/`RXD` silkscreen labels relative to the MCU. If you see `Bus status: FC11=0 FC03=0` in the ESPHome log 15 seconds after powering the EuroAir, swap `GPIO16` and `GPIO17` — or `A` and `B`.)*

---

## Repository Structure

```text
swentibold-euroair-esphome/
├── README.md                                # English documentation
├── README.de.md                             # German documentation (Deutsch)
├── LICENSE
├── esphome/
│   ├── swentibold-euroair.yaml              # ESPHome configuration (ESP-IDF framework)
│   ├── euroair_slave.h                      # C++ Carel th-Tune Modbus RTU slave driver
│   └── secrets.yaml.example                 # Template for Wi-Fi, OTA & API encryption keys
├── homeassistant/
│   ├── automations/
│   │   ├── room_temperature_sync.yaml       # Syncs an indoor temp sensor to register 0x0085
│   │   └── demand_controlled_ventilation.yaml # CO2/RH hysteresis + 0W plug + <10°C & 23–6h Stage 3 locks
│   └── dashboards/
│       └── home_climate_dashboard.yaml      # 3-column Sections dashboard with animated SVG tachometer
└── docs/
    ├── modbus_protocol.md                   # Complete reverse-engineered SK1 Modbus register & frame spec
    └── images/
        ├── euroair-electronics-overview.jpg
        └── euroair-pcbs-sk1-detail.jpg
```

---

## Installation & Setup

### 1. Verify EuroAir Unit Parameters (One-Time Check)
On the EuroAir's built-in 3-digit top LED panel, hold `MODE` for 5 seconds, select **Menu 4** (default installer code `312`), and verify:
- **`P40 = 1`** (if your unit has a summer bypass damper installed)
- **`P55 = 0`** (standard NC contact across `SK6` 4+5)

### 2. Flash ESPHome
1. Copy [`esphome/swentibold-euroair.yaml`](esphome/swentibold-euroair.yaml) and [`esphome/euroair_slave.h`](esphome/euroair_slave.h) into your ESPHome configuration directory.
2. Add the secret keys from [`esphome/secrets.yaml.example`](esphome/secrets.yaml.example) to your `secrets.yaml` (generate `api_encryption_key` via `openssl rand -base64 32`).
3. Compile and flash to your ESP32.
4. Power on the EuroAir unit and check the ESPHome logs. Within seconds you should see:
   - `FC11=1` and `CRC_Err=0` in the periodic `Bus status:` debug line
   - Live values updating for **Extract Air Temperature**, **Exhaust / Outdoor Temperature**, and **Unit Clock**.
5. Add the discovered `Swentibold EuroAir` device in Home Assistant under **Settings → Devices & Services → ESPHome**.

### 3. Configure Home Assistant Automations
Create a manual Home Assistant backup first (**Settings → System → Backups**), then add the automations via **Settings → Automations & Scenes → Create Automation → `⋮` → Edit in YAML**:

1. **[`room_temperature_sync.yaml`](homeassistant/automations/room_temperature_sync.yaml):** Keeps register `0x0085` updated with your real living-room temperature so automatic `P41` summer damper control works accurately without a wall thermostat.
2. **[`demand_controlled_ventilation.yaml`](homeassistant/automations/demand_controlled_ventilation.yaml):** Implements a 4-level hysteresis state machine:

| Level | Turn-On / Step-Up Threshold | Step-Down / Turn-Off Threshold | Notes & Lockouts |
| :--- | :--- | :--- | :--- |
| **OFF (`0 W`)** | — | **CO₂ < 780 ppm** AND **RH < 54 %** | Enforces **15 min minimum runtime** before cutting power |
| **Stage 1** | **CO₂ ≥ 950 ppm** OR **RH ≥ 58 %*** | Runs until `< 780 ppm` & `< 54 %` | Quiet base ventilation; 12 s post-boot handshake re-assert |
| **Stage 2** | **CO₂ ≥ 1150 ppm** OR **RH ≥ 63 %*** | Holds until `< 1000 ppm` & `< 59 %` | Also acts as ceiling whenever Stage 3 is locked out |
| **Stage 3** | **CO₂ ≥ 1500 ppm** OR **RH ≥ 70 %*** | Holds until `< 1300 ppm` & `< 65 %` | **Locked out if Outdoor < 10.0 °C OR during 23:00–06:00** |

*\*Humidity demand only triggers if indoor absolute humidity exceeds outdoor absolute humidity by > `1.0 g/m³`.*

#### Entity Mapping Reference
Replace these placeholder entity IDs in the automation and dashboard YAML files with your own Home Assistant entities:

| Placeholder Entity ID | Description |
| :--- | :--- |
| `switch.ventilation_power` | Smart plug switching 230 V power to the EuroAir |
| `sensor.ventilation_power_watts` | Live power draw (`W`) from the smart plug |
| `sensor.office_carbon_dioxide` / `_humidity` / `_temperature` | Room 1 air-quality & temperature sensors |
| `sensor.living_room_carbon_dioxide` / `_humidity` / `_temperature` | Room 2 air-quality & temperature sensors (also synced to `0x0085`) |
| `sensor.bedroom_carbon_dioxide` / `_humidity` / `_temperature` | Room 3 air-quality & temperature sensors |
| `sensor.outdoor_temperature` / `sensor.outdoor_humidity` | Outdoor weather module (falls back automatically to EuroAir NTC `0x00B3`) |
| `sensor.outdoor_absolute_humidity` | Optional outdoor absolute humidity sensor in `g/m³` |
| `sensor.time` | Built-in Home Assistant `time_date` time sensor (`HH:MM`) for live dashboard quiet-hour updates |

### 4. Set Up the Home Climate Dashboard
1. Install **[`custom:button-card`](https://github.com/custom-cards/button-card)** from HACS / Home Assistant Marketplace (all other cards use built-in Home Assistant `Sections`, `Tile`, `Gauge`, and `History-Graph` cards).
2. Ensure `sensor.time` is enabled (built-in `Time & Date` integration) so quiet-hour badges and runtime countdowns refresh every minute.
3. Go to **Settings → Dashboards → Add Dashboard → New dashboard from scratch**, open it, click **Edit (pencil) → `⋮` → Raw configuration editor**, and paste [`homeassistant/dashboards/home_climate_dashboard.yaml`](homeassistant/dashboards/home_climate_dashboard.yaml).

---

## Protocol Documentation

For full details on the reverse-engineered RS-485 bus framing, Carel `th-Tune` handshake, `FC 0x0A` proprietary heartbeat, register addresses, and the `0x008C` + `0x00B5` virtual menu protocol, see **[`docs/modbus_protocol.md`](docs/modbus_protocol.md)**.

---

## Disclaimer & License

This is an independent community project and is not affiliated with or endorsed by Swentibold, VDH Products, or Carel. Working near mains voltage carries risk of electric shock — modify and operate your equipment at your own risk.

Released under the [MIT License](LICENSE).
