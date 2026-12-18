# Swentibold EuroAir (`SK1`) — Reverse-Engineered Modbus RTU Protocol

This document describes the RS-485 communication protocol on terminal **`SK1`** of the **Swentibold EuroAir** base board (**VDH Products `053191W2_T` / `967.280001`**, firmware **`P95 = 1.24`**, paired with Bypass Board **`053487W2_T` / `967.280003`**).

---

## 1. Bus Topology & Serial Parameters

- **Physical Layer:** 2-wire RS-485 (`A`, `B`, signal `GND`; Pin 1 carries `+24 V` for the original wall terminal and must **not** be connected to a 3.3 V MCU)
- **Baud Rate & Framing:** `9600 baud`, `8` data bits, `No` parity, `1` stop bit (`9600 8N1`)
- **Bus Master:** Swentibold EuroAir Base Board (`053191W2_T`)
- **Bus Slave:** Carel `th-Tune` (`DE303-6`) room terminal at **Slave ID `0x01`** (emulated by the ESP32)
- **Normal Poll Cadence:** ~1.25 s per full read/write cycle (accelerates to ~300–350 ms when an interactive submenu is open)

---

## 2. Special & Non-Standard Frames

### 2.1 Startup Device-ID Handshake (`FC 0x11` — Report Server ID)
On bus startup (or if communication times out), the EuroAir Master sends a 4-byte `FC 0x11` request:

```text
Request (4 bytes):   01 11 C0 2C
```

The Slave (`0x01`) **must** respond with the exact 17-byte Carel `th-Tune` identification payload (15 bytes + 2-byte Modbus CRC16 `3A 45`), otherwise the EuroAir mainboard refuses to enter normal polling:

```text
Response (17 bytes): 01 11 0C BD FF 01 37 01 04 00 00 00 B8 00 00 3A 45
```

### 2.2 Proprietary 30-Second Heartbeat (`FC 0x0A`)
Every **30 seconds**, the Master transmits a **13-byte** frame with Function Code `0x0A`, for example:

```text
01 0A 05 00 00 00 00 00 BD 01 3C 00 EA
01 0A 05 00 00 00 00 00 BD 01 06 00 A2
```

Crucial parser details:
1. **No Standard Modbus CRC16:** The trailing bytes of this 13-byte frame do **not** match standard Modbus CRC16 (`0xA001` polynomial).
2. **No Response Expected:** The Slave must silently consume all 13 bytes without replying.
3. **Why Naive Parsers Fail:** If a Modbus parser assumes an 8-byte frame or relies on CRC scanning/short bus-silence timeouts, it splits the 13-byte `FC 0x0A` frame into fragments, causing spurious CRC errors every 30 seconds and occasional Master `FC 0x11` re-handshakes. Explicitly waiting for `rx_len >= 13` whenever `rx_buf[1] == 0x0A` yields **`CRC_Err = 0`** indefinitely.

---

## 3. Cyclic Master Read Polls (`Slave -> Master`)

During normal operation, the EuroAir Master polls four blocks from Slave `0x01` every ~1.25 s, plus a fifth block whenever an interactive menu is active:

| Function Code | Start Address | Qty | Range | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **`FC 0x01`** | `0x0001` | `1` | `Coil 0x0001` | **Holiday / Night Mode** (`0` = normal, `1` = night/holiday active) |
| **`FC 0x03`** | `0x0083` | `3` | `0x0083..0x0085` | Raw key bitmask (`0x0083`), key hold counter (`0x0084`), **Room Temperature (`0x0085`)** |
| **`FC 0x03`** | `0x008C` | `5` | `0x008C..0x0090` | **Menu ID (`0x008C`)**, **Fan Stage (`0x008D`)**, `0x008E`, Active Flag (`0x008F`), **`P41` Setpoint (`0x0090`)** |
| **`FC 0x03`** | `0x00F2` | `6` | `0x00F2..0x00F7` | Real-Time Clock (`Year, Month, Day, Weekday, Hour, Minute`) |
| **`FC 0x03`** | `0x00B5` | `1` | `0x00B5` | **Active Menu Value (`0x00B5`)** — *polled ONLY while `0x008C` is set to a submenu (`6`, `7`, `8`)* |

---

## 4. Complete Coil & Holding Register Map

### 4.1 Coils

| Address | Direction | Values | Description |
| :--- | :--- | :--- | :--- |
| `0x0001` | R/W | `0` / `1` | **Holiday / Night Mode.** Master confirms activation by setting Bit `2` (`0x0004`, moon icon) in `0x00BD`. Note: `Coil 1` alone overrides automatic time schedules, not a manual fan stage `2`/`3` in `0x008D`; therefore `set_night_mode(true)` saves the daytime stage and sets `0x008D = 1` (restoring the saved stage on exit). |
| `0x0010`, `0x0041` | Master → Slave | `1` | Initialization flags written by Master via `FC 0x0F` after `FC 0x11` handshake. |

### 4.2 Holding Registers

| Address | Direction | Scale / Type | Description |
| :--- | :--- | :--- | :--- |
| `0x0083` | Slave → Master | Bitmask | Raw key bitmask (`0x0001`, `0x0010`, `0x0020`, `0x0040`, etc.). Not needed for normal control because `th-Tune` evaluates button presses locally into `0x008C`, `0x008D`, `0x0090`, and `0x00B5`. |
| `0x0084` | Slave → Master | `uint16` | Key-hold duration counter accompanying `0x0083`. |
| `0x0085` | Slave → Master | `int16 × 0.1 °C` | **Room Temperature Input** (`200` = `20.0 °C`). Used by the EuroAir as indoor reference for automatic summer damper control (`P41`). |
| `0x008C` | R/W | Enum (`5..8`) | **Screen / Menu Selector:** `5` = Standard screen; `6` = `"Filt"` (Filter Reset menu); `7` = `"ByPs"` (Manual Summer Damper menu); `8` = `"tenP"` (Heating/Cooling setpoint `P70`). |
| `0x008D` | R/W | `1`, `2`, `3` | **Fan Speed Stage** (`1` = Low, `2` = Medium, `3` = High). Directly writable! |
| `0x008F` | Master → Slave | `1` | Unit active flag. Always forced back to `1` by the Master (the EuroAir cannot be powered completely off via the wall controller). |
| `0x0090` | R/W | `uint16 × 0.1 °C` | **Summer Damper Opening Temperature (`P41`)**, range `150..300` (`15.0..30.0 °C`). |
| `0x0091` | R | `300` | Upper bound for `P41` (`30.0 °C`). |
| `0x0092` | R | `150` | Lower bound for `P41` (`15.0 °C`). |
| `0x009D` | Master → Slave | `int16 × 0.1 °C` | **Live Extract Air Temperature** (`Ablufttemperatur`) measured inside the unit. Read-only telemetry! |
| `0x00A5`, `0x00A6` | Master → Slave | `0x0400`, `0x01E0` | Carel `th-Tune` display configuration constants written at startup. |
| `0x00AE..0x00B2` | Master → Slave | `0x007F`, `0x4411` | Carel `th-Tune` segment/configuration initialization block. |
| `0x00B3` | Master → Slave | `int16 × 0.1 °C` | **Live Exhaust / Outdoor Air Temperature** (`Fortluft-/Außentemperatur`) measured inside the unit. Read-only telemetry! |
| `0x00B4` | Master → Slave | `0x0011` / `0x0040` | LCD display mode (`0x0011` normal, `0x0040` menu refresh strobe). |
| `0x00B5` | R/W (in Menu) | `uint16` | **Menu Parameter Value** displayed in the upper digits (`0`/`1` in `"Filt"` & `"ByPs"`, `180` = `18.0 °C` in `"tenP"`). |
| `0x00B7`, `0x00B6` | Master → Slave | 4-byte ASCII | **4-Character LCD Text** (Big-Endian: `0x00B7` = chars 1–2, `0x00B6` = chars 3–4). Carries menu names (`"Filt"`, `"ByPs"`, `"tenP"`) and active fault codes (`"Ft"`, `"Fa"`, `"oO"`, etc.). |
| `0x00B8` | Master → Slave | Flags | Value formatting flags (`0x0090` = integer, `0x09C1` = `°C` with 1 decimal). |
| `0x00BD` | Master → Slave | Bitmask | **Status Icons Bitmask** (Bit `2` / `0x0004` = Night/Holiday moon icon). |
| `0x00F2..0x00F7` | R/W | `uint16` | **RTC Clock:** `0x00F2` Year (`0..99`), `0x00F3` Month, `0x00F4` Day, `0x00F5` Weekday (`1..7`), `0x00F6` Hour, `0x00F7` Minute. |

---

## 5. Submenu Write Protocol (`0x008C` + `0x00B5`)

On a physical Carel `th-Tune`, pressing `mode` advances `0x008C` to `6` (`"Filt"`) or `7` (`"ByPs"`). Turning the rotary knob and pressing it to confirm `"set"` places the confirmed value (`0` or `1`) into **`0x00B5`**, which the EuroAir Master actively polls via `FC 0x03 Start=0x00B5 Qty=1` while the menu is open.

`euroair_slave.h` replicates this cleanly in a 4-phase non-blocking state machine (`start_menu_job(menu_code, target_val)`):

1. **Clean Rising Edge (Phase 1, optional):** If `0x008C != 5`, hold `0x008C = 5` for 1 Master read so consecutive menu jobs always produce a clean `5 -> menu_code` transition.
2. **Open Menu (Phase 2):** Hold `0x008C = menu_code` (`6` or `7`) for 2 Master reads of `0x008C` while allowing the Master to write initial `0x00B5..0x00B8` (`"Filt"` or `"ByPs"` + current internal parameter state).
3. **Commit Value (Phase 3):** Set `regs[0x00B5] = target_val` (`1` or `0`), block Master writes to `0x00B5`, and wait until the Master has read `0x00B5` **3 times** via `FC 0x03`.
4. **Return to Normal Screen (Phase 4):** Set `0x008C = 5`, wait 2 Master reads of `0x008C`, and clear cached menu text in `0x00B6`/`0x00B7` so `"ByPs"`/`"Filt"` does not linger in the virtual display sensor (any genuine hardware fault code is immediately re-written by the Master on the next cycle).

> **Note on Winter Cold-Air Protection (`P43`):** By factory default (`P43 = 15.0 °C`), the EuroAir firmware inhibits opening the physical 24 V summer bypass damper when outdoor/exhaust temperature is below `15.0 °C` to prevent blowing freezing air past the heat exchanger into living spaces.

---

## 6. ASCII Fault & Status Codes (`0x00B7` + `0x00B6`)

| LCD Code | Hex (`0x00B7` / `0x00B6`) | Meaning |
| :--- | :--- | :--- |
| **`Ft`** | `"Ft"` | Supply air filter dirty (timer expired or `DP-LA` pressure switch tripped) |
| **`Fa`** | `"Fa"` | Extract air filter dirty (timer expired or `DP-BLA` pressure switch tripped) |
| **`Et`** | `"Et"` | Supply fan fault (tacho / `FSP` fault) |
| **`Ea`** | `"Ea"` | Extract fan fault (tacho / `FSP` fault) |
| **`oO`** | `"oO"` | Frost protection active (supply fan reduced because exhaust air < `P30`) |
| **`-t-`** | `"-t-"` | Internal schedule clock not programmed / lost power |
| **`EP`** | `"EP"` | External air underpressure switch tripped for > 1 minute |
| **`E1`..`E5`** | `"E1"`..`"E5"` | NTC temperature sensor fault (`E1` Exhaust, `E2` Supply, `E3` Extract, `E4` Intake, `E5` Outdoor) |

---

## 7. Implementation Pitfalls Solved in `euroair_slave.h`

1. **Write-Echo Race Condition:** The EuroAir Master sends ~10 `FC 0x06` single-register writes per cycle vs. only 1 `FC 0x03` read. Without a write-hold counter (`hold_reg_reads[addr] = 4`, 6 s timeout), a register change from Home Assistant is overwritten by an incoming `FC 0x06` echo milliseconds before the next `FC 0x03` poll reads it.
2. **ESP-IDF Hardware UART FIFO Chunking (`RX Full Threshold = 8`):** At 9600 baud, 8 bytes take `8.33 ms` to fill the ESP32 hardware UART FIFO before `uart->available()` updates. Using a naive `4 ms` bus-silence timeout chops multi-register `FC 0x10` writes in half. `euroair_slave.h` parses deterministic frame lengths with **0 ms added latency** as soon as `rx_len >= expected_frame_len(...)` and only flushes stale fragments after `35 ms` of bus silence.
