#pragma once
#include "esphome.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace euroair {

// 256 Holding Registers and 128 Coils for Slave ID 0x01 (Carel th-Tune Room Terminal Emulation)
static uint16_t regs[256] = {0};
static bool coils[128] = {false};
static bool initialized = false;

// Saved daytime fan stage restored when exiting Holiday / Night mode
static uint16_t saved_day_stage = 2;

// Write-hold counters for registers/coils modified by Home Assistant
// Prevents Master FC 0x06 status echoes from overwriting changes before FC 0x03 reads them
static uint8_t hold_reg_reads[256] = {0};
static uint32_t hold_reg_until_ms[256] = {0};
static uint8_t hold_coil_reads[128] = {0};
static uint32_t hold_coil_until_ms[128] = {0};

// Non-blocking state machine for Carel th-Tune menu edits via 0x008C + 0x00B5
// Menu 6 = "Filt" (1 = reset internal hardware filter timer on EuroAir base board)
// Menu 7 = "ByPs" (1 = open manual summer damper, 0 = automatic / closed)
static uint8_t job_phase = 0;
static uint16_t job_menu = 5;
static uint16_t job_target_val = 0;
static uint8_t job_read_count = 0;
static uint8_t job_cycles_8c = 0;
static uint32_t job_timeout_ms = 0;
static uint16_t last_master_b5 = 0;
static bool master_sent_b5 = false;

// UART1 receive buffer
static uint8_t rx_buf[256];
static size_t rx_len = 0;
static uint32_t last_rx_ms = 0;

// Diagnostic frame counters (logged once every 60 s at DEBUG level)
static uint32_t cnt_fc11 = 0;
static uint32_t cnt_fc01 = 0;
static uint32_t cnt_fc03 = 0;
static uint32_t cnt_fc06 = 0;
static uint32_t cnt_fc0f = 0;
static uint32_t cnt_fc10 = 0;
static uint32_t cnt_fc0a = 0;
static uint32_t cnt_crc_err = 0;
static uint32_t last_heartbeat_ms = 0;

static uint8_t last_fc0a[16] = {0};
static size_t last_fc0a_len = 0;

inline void init_defaults() {
  if (initialized) return;
  initialized = true;
  regs[0x0085] = 200;  // Room temperature default: 20.0 °C
  regs[0x008C] = 5;    // Standard operating screen: 5
  if (regs[0x008D] < 1 || regs[0x008D] > 3) {
    regs[0x008D] = 1;  // Fan stage default: 1
  }
  regs[0x008F] = 1;    // Unit active flag (always forced to 1 by Master)
  if (regs[0x0090] < 150 || regs[0x0090] > 300) {
    regs[0x0090] = 210;  // Damper opening threshold (P41) default: 21.0 °C
  }
  regs[0x0091] = 300;  // Max P41 threshold: 30.0 °C
  regs[0x0092] = 150;  // Min P41 threshold: 15.0 °C
  regs[0x009D] = 200;  // Extract air temperature initial placeholder (updated by Master)
  regs[0x00B3] = 100;  // Exhaust / outdoor temperature initial placeholder (updated by Master)
  regs[0x00B4] = 17;   // Standard LCD display mode (0x0011)
  regs[0x00F2] = 26;   // RTC Year
  regs[0x00F3] = 1;    // RTC Month
  regs[0x00F4] = 1;    // RTC Day
  regs[0x00F5] = 1;    // RTC Weekday
  regs[0x00F6] = 0;    // RTC Hour
  regs[0x00F7] = 0;    // RTC Minute
}

inline void clear_cached_display_text() {
  regs[0x00B6] = 0;
  regs[0x00B7] = 0;
}

inline std::string get_lcd_text4() {
  const char raw[4] = {
      static_cast<char>((regs[0x00B7] >> 8) & 0xFF),
      static_cast<char>(regs[0x00B7] & 0xFF),
      static_cast<char>((regs[0x00B6] >> 8) & 0xFF),
      static_cast<char>(regs[0x00B6] & 0xFF),
  };
  char out[5];
  size_t pos = 0;
  for (char c : raw) {
    if (c > 0x20 && c <= 0x7E) {
      out[pos++] = c;
    }
  }
  out[pos] = '\0';
  return std::string(out);
}

inline void set_reg_from_ha(uint16_t addr, uint16_t val, uint8_t hold_polls = 4) {
  init_defaults();
  if (addr >= 256) return;
  regs[addr] = val;
  hold_reg_reads[addr] = hold_polls;
  hold_reg_until_ms[addr] = millis() + 6000;
  ESP_LOGI("euroair", "HA -> reg[0x%04X] = %u (0x%04X)", addr, val, val);
}

inline void set_coil_from_ha(uint16_t addr, bool val, uint8_t hold_polls = 4) {
  init_defaults();
  if (addr >= 128) return;
  coils[addr] = val;
  hold_coil_reads[addr] = hold_polls;
  hold_coil_until_ms[addr] = millis() + 6000;
  ESP_LOGI("euroair", "HA -> coil[0x%04X] = %d", addr, val ? 1 : 0);
}

inline void set_night_mode(bool enable) {
  init_defaults();
  if (enable) {
    if (regs[0x008D] >= 2 && regs[0x008D] <= 3) {
      saved_day_stage = regs[0x008D];
    }
    set_coil_from_ha(0x0001, true, 4);
    set_reg_from_ha(0x008D, 1, 4);
    ESP_LOGI("euroair", "Night mode ON -> Stage 1 (saved daytime stage: %u)", saved_day_stage);
  } else {
    set_coil_from_ha(0x0001, false, 4);
    uint16_t restore_st = (saved_day_stage >= 1 && saved_day_stage <= 3) ? saved_day_stage : 2;
    set_reg_from_ha(0x008D, restore_st, 4);
    ESP_LOGI("euroair", "Night mode OFF -> restored Stage %u", restore_st);
  }
}

inline void start_menu_job(uint16_t menu_code, uint16_t target_val) {
  init_defaults();
  job_menu = menu_code;
  job_target_val = target_val;
  job_read_count = 0;
  job_cycles_8c = 0;
  job_timeout_ms = millis() + 15000;
  master_sent_b5 = false;
  hold_reg_reads[0x008C] = 0;
  hold_reg_reads[0x00B5] = 0;

  if (regs[0x008C] != 5) {
    // If another menu was still open, return to 5 for 1 read cycle first
    job_phase = 1;
    regs[0x008C] = 5;
  } else {
    job_phase = 2;
    regs[0x008C] = menu_code;
  }
  ESP_LOGI("euroair", "Starting menu write: menu %u -> target B5=%u", menu_code, target_val);
}

inline bool is_menu_job_active() {
  return job_phase != 0;
}

inline bool is_reg_held(uint16_t addr) {
  if (addr >= 256 || hold_reg_reads[addr] == 0) return false;
  if (static_cast<int32_t>(hold_reg_until_ms[addr] - millis()) <= 0) {
    hold_reg_reads[addr] = 0;
    return false;
  }
  return true;
}

inline bool is_coil_held(uint16_t addr) {
  if (addr >= 128 || hold_coil_reads[addr] == 0) return false;
  if (static_cast<int32_t>(hold_coil_until_ms[addr] - millis()) <= 0) {
    hold_coil_reads[addr] = 0;
    return false;
  }
  return true;
}

inline uint16_t modbus_crc16(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) {
      if (crc & 0x0001)
        crc = (crc >> 1) ^ 0xA001;
      else
        crc >>= 1;
    }
  }
  return crc;
}

inline void send_frame(esphome::uart::UARTComponent *uart,
                       esphome::GPIOPin *de_pin,
                       const uint8_t *data, size_t len) {
  if (de_pin != nullptr) {
    de_pin->digital_write(true);
    delayMicroseconds(100);
  }
  uart->write_array(data, len);
  uart->flush();
  if (de_pin != nullptr) {
    delayMicroseconds(100);
    de_pin->digital_write(false);
  }
}

inline void send_with_crc(esphome::uart::UARTComponent *uart,
                          esphome::GPIOPin *de_pin,
                          uint8_t *frame, size_t data_len) {
  uint16_t crc = modbus_crc16(frame, data_len);
  frame[data_len] = crc & 0xFF;
  frame[data_len + 1] = (crc >> 8) & 0xFF;
  send_frame(uart, de_pin, frame, data_len + 2);
}

inline void log_heartbeat() {
  uint32_t now = millis();
  if ((now - last_heartbeat_ms) < 60000) return;
  last_heartbeat_ms = now;
  ESP_LOGD("euroair",
           "Bus status: FC11=%u FC01=%u FC03=%u FC06=%u FC0F=%u FC10=%u FC0A=%u CRC_Err=%u",
           static_cast<unsigned>(cnt_fc11), static_cast<unsigned>(cnt_fc01),
           static_cast<unsigned>(cnt_fc03), static_cast<unsigned>(cnt_fc06),
           static_cast<unsigned>(cnt_fc0f), static_cast<unsigned>(cnt_fc10),
           static_cast<unsigned>(cnt_fc0a), static_cast<unsigned>(cnt_crc_err));
}

inline void on_master_write_reg(uint16_t addr, uint16_t val) {
  if (addr >= 256 || is_reg_held(addr)) return;

  if (job_phase != 0) {
    // Keep menu open during an active menu write sequence
    if (addr == 0x008C) return;
    if (addr == 0x00B5) {
      if (job_phase == 2) {
        last_master_b5 = val;
        master_sent_b5 = true;
      } else if (job_phase == 3 || job_phase == 4) {
        return;
      }
    }
  }

  uint16_t old_val = regs[addr];
  if (old_val != val) {
    regs[addr] = val;
    ESP_LOGD("euroair", "Master -> reg[0x%04X]: %u (0x%04X) -> %u (0x%04X)",
             addr, old_val, old_val, val, val);
  }
}

inline void after_master_read_cycle(uint16_t start, uint16_t qty) {
  if (job_phase == 0) return;

  const bool reads_8c = (start <= 0x008C && (start + qty) > 0x008C);
  const bool reads_b5 = (start <= 0x00B5 && (start + qty) > 0x00B5);

  if (job_phase == 1 && reads_8c) {
    job_phase = 2;
    job_read_count = 0;
    regs[0x008C] = job_menu;
    return;
  }

  if (job_phase == 2 && reads_8c) {
    job_read_count++;
    if (job_read_count >= 2) {
      uint16_t prev = master_sent_b5 ? last_master_b5 : regs[0x00B5];
      regs[0x00B5] = job_target_val;
      job_phase = 3;
      job_read_count = 0;
      job_cycles_8c = 0;
      ESP_LOGI("euroair", "Menu %u open (text=\"%s\", previous B5=%u) -> committing B5=%u",
               job_menu, get_lcd_text4().c_str(), prev, job_target_val);
    }
    return;
  }

  if (job_phase == 3) {
    if (reads_b5) {
      job_read_count++;
    }
    if (reads_8c) {
      job_cycles_8c++;
    }
    if (job_read_count >= 3 || job_cycles_8c >= 5) {
      regs[0x008C] = 5;
      job_phase = 4;
      job_read_count = 0;
    }
    return;
  }

  if (job_phase == 4 && reads_8c) {
    job_read_count++;
    if (job_read_count >= 2) {
      job_phase = 0;
      clear_cached_display_text();
      ESP_LOGI("euroair", "Menu write completed (menu %u -> B5=%u, back on main screen)",
               job_menu, job_target_val);
    }
  }
}

inline size_t expected_frame_len(const uint8_t *f, size_t avail) {
  if (avail < 2) return 0;
  uint8_t fc = f[1];
  switch (fc) {
    case 0x11: return 4;
    case 0x01:
    case 0x02:
    case 0x03:
    case 0x04:
    case 0x05:
    case 0x06: return 8;
    case 0x0F:
    case 0x10:
      if (avail < 7) return 0;
      return 9U + static_cast<size_t>(f[6]);
    default: return 0;
  }
}

inline void handle_fc0a(const uint8_t *f, size_t len) {
  cnt_fc0a++;
  size_t cmp_len = (len < sizeof(last_fc0a)) ? len : sizeof(last_fc0a);
  if (cmp_len != last_fc0a_len || memcmp(f, last_fc0a, cmp_len) != 0) {
    memcpy(last_fc0a, f, cmp_len);
    last_fc0a_len = cmp_len;
    char hex[64];
    size_t pos = 0;
    for (size_t i = 0; i < len && (pos + 4) < sizeof(hex); i++) {
      pos += snprintf(hex + pos, sizeof(hex) - pos, "%02X ", f[i]);
    }
    ESP_LOGD("euroair", "Proprietary FC 0x0A frame (%u bytes): %s",
             static_cast<unsigned>(len), hex);
  }
}

inline void handle_frame(esphome::uart::UARTComponent *uart,
                         esphome::GPIOPin *de_pin,
                         const uint8_t *f, size_t len) {
  if (len < 4 || (f[0] != 0x01 && f[0] != 0x00)) return;

  uint8_t addr_id = f[0];
  uint8_t fc = f[1];

  if (fc == 0x0A) {
    handle_fc0a(f, len);
    return;
  }

  // Never respond to Modbus broadcast frames (Slave ID 0x00)
  if (addr_id == 0x00) return;

  uint8_t resp[256];

  // FC 0x11: Report Server ID (Carel th-Tune startup handshake)
  if (fc == 0x11) {
    cnt_fc11++;
    static const uint8_t id_resp[] = {
        0x01, 0x11, 0x0C, 0xBD, 0xFF, 0x01, 0x37, 0x01, 0x04,
        0x00, 0x00, 0x00, 0xB8, 0x00, 0x00, 0x3A, 0x45};
    send_frame(uart, de_pin, id_resp, sizeof(id_resp));
    return;
  }

  // FC 0x01: Read Coils
  if (fc == 0x01 && len >= 8) {
    cnt_fc01++;
    uint16_t start = (f[2] << 8) | f[3];
    uint16_t qty = (f[4] << 8) | f[5];
    if (qty == 0 || qty > 128) return;
    uint8_t byte_cnt = (qty + 7) / 8;
    resp[0] = 0x01;
    resp[1] = 0x01;
    resp[2] = byte_cnt;
    memset(&resp[3], 0, byte_cnt);
    for (uint16_t i = 0; i < qty; i++) {
      uint16_t caddr = start + i;
      if (caddr < 128) {
        if (coils[caddr]) {
          resp[3 + (i / 8)] |= (1 << (i % 8));
        }
        if (is_coil_held(caddr) && hold_coil_reads[caddr] > 0) {
          hold_coil_reads[caddr]--;
        }
      }
    }
    send_with_crc(uart, de_pin, resp, 3 + byte_cnt);
    return;
  }

  // FC 0x03 / FC 0x04: Read Holding / Input Registers
  if ((fc == 0x03 || fc == 0x04) && len >= 8) {
    cnt_fc03++;
    uint16_t start = (f[2] << 8) | f[3];
    uint16_t qty = (f[4] << 8) | f[5];
    if (qty == 0 || qty > 120) return;

    resp[0] = 0x01;
    resp[1] = fc;
    resp[2] = qty * 2;
    for (uint16_t i = 0; i < qty; i++) {
      uint16_t raddr = start + i;
      uint16_t val = (raddr < 256) ? regs[raddr] : 0;
      resp[3 + i * 2] = (val >> 8) & 0xFF;
      resp[4 + i * 2] = val & 0xFF;
      if (raddr < 256 && is_reg_held(raddr) && hold_reg_reads[raddr] > 0) {
        hold_reg_reads[raddr]--;
      }
    }
    send_with_crc(uart, de_pin, resp, 3 + qty * 2);
    after_master_read_cycle(start, qty);
    return;
  }

  // FC 0x05: Write Single Coil
  if (fc == 0x05 && len >= 8) {
    uint16_t addr = (f[2] << 8) | f[3];
    uint16_t val = (f[4] << 8) | f[5];
    if (addr < 128 && !is_coil_held(addr)) {
      coils[addr] = (val == 0xFF00);
    }
    memcpy(resp, f, 6);
    send_with_crc(uart, de_pin, resp, 6);
    return;
  }

  // FC 0x06: Write Single Register
  if (fc == 0x06 && len >= 8) {
    cnt_fc06++;
    uint16_t addr = (f[2] << 8) | f[3];
    uint16_t val = (f[4] << 8) | f[5];
    on_master_write_reg(addr, val);
    memcpy(resp, f, 6);
    send_with_crc(uart, de_pin, resp, 6);
    return;
  }

  // FC 0x0F: Write Multiple Coils
  if (fc == 0x0F && len >= 9) {
    cnt_fc0f++;
    uint16_t start = (f[2] << 8) | f[3];
    uint16_t qty = (f[4] << 8) | f[5];
    for (uint16_t i = 0; i < qty; i++) {
      uint16_t caddr = start + i;
      if (caddr < 128 && static_cast<size_t>(7 + (i / 8)) < (len - 2) && !is_coil_held(caddr)) {
        coils[caddr] = ((f[7 + (i / 8)] >> (i % 8)) & 0x01) != 0;
      }
    }
    memcpy(resp, f, 6);
    send_with_crc(uart, de_pin, resp, 6);
    return;
  }

  // FC 0x10: Write Multiple Registers
  if (fc == 0x10 && len >= 9) {
    cnt_fc10++;
    uint16_t start = (f[2] << 8) | f[3];
    uint16_t qty = (f[4] << 8) | f[5];
    for (uint16_t i = 0; i < qty; i++) {
      if ((start + i) < 256 && static_cast<size_t>(8 + i * 2) < (len - 2)) {
        uint16_t val = (f[7 + i * 2] << 8) | f[8 + i * 2];
        on_master_write_reg(start + i, val);
      }
    }
    memcpy(resp, f, 6);
    send_with_crc(uart, de_pin, resp, 6);
    return;
  }
}

inline void poll(esphome::uart::UARTComponent *uart,
                 esphome::GPIOPin *de_pin = nullptr) {
  init_defaults();

  if (job_phase != 0 && static_cast<int32_t>(millis() - job_timeout_ms) >= 0) {
    job_phase = 0;
    regs[0x008C] = 5;
    clear_cached_display_text();
    ESP_LOGW("euroair", "Menu write timed out -> returning to main screen (0x008C=5)");
  }

  while (uart->available()) {
    uint8_t b;
    if (uart->read_byte(&b)) {
      if (rx_len < sizeof(rx_buf)) {
        rx_buf[rx_len++] = b;
      } else {
        rx_len = 0;
      }
      last_rx_ms = millis();
    }
  }

  log_heartbeat();

  while (rx_len > 0) {
    if (rx_buf[0] != 0x01 && rx_buf[0] != 0x00) {
      if (rx_len > 1) {
        memmove(rx_buf, rx_buf + 1, rx_len - 1);
      }
      rx_len--;
      continue;
    }

    if (rx_len < 4) break;

    // Proprietary 13-byte FC 0x0A heartbeat sent every 30 s (does not use Modbus CRC16)
    if (rx_buf[1] == 0x0A) {
      if (rx_len < 13) break;
      handle_fc0a(rx_buf, 13);
      if (rx_len > 13) {
        memmove(rx_buf, rx_buf + 13, rx_len - 13);
      }
      rx_len -= 13;
      continue;
    }

    size_t flen = expected_frame_len(rx_buf, rx_len);
    if (flen == 0) {
      if ((rx_buf[1] == 0x0F || rx_buf[1] == 0x10) && rx_len < 7) {
        break;
      }
      if ((millis() - last_rx_ms) >= 15) {
        if (modbus_crc16(rx_buf, rx_len) == 0) {
          handle_frame(uart, de_pin, rx_buf, rx_len);
          rx_len = 0;
          break;
        }
        cnt_crc_err++;
        memmove(rx_buf, rx_buf + 1, rx_len - 1);
        rx_len--;
        continue;
      }
      break;
    }

    if (rx_len < flen) break;

    if (modbus_crc16(rx_buf, flen) == 0) {
      handle_frame(uart, de_pin, rx_buf, flen);
      if (rx_len > flen) {
        memmove(rx_buf, rx_buf + flen, rx_len - flen);
      }
      rx_len -= flen;
    } else {
      cnt_crc_err++;
      memmove(rx_buf, rx_buf + 1, rx_len - 1);
      rx_len--;
    }
  }

  if (rx_len > 0 && (millis() - last_rx_ms) >= 35) {
    rx_len = 0;
  }
}

inline bool is_bus_active() {
  return last_rx_ms != 0 && (millis() - last_rx_ms) < 10000;
}

inline float get_temp_extract() {
  return static_cast<int16_t>(regs[0x009D]) / 10.0f;
}

inline float get_temp_exhaust() {
  return static_cast<int16_t>(regs[0x00B3]) / 10.0f;
}

inline bool is_night_mode_active() {
  return (regs[0x00BD] & 0x0004) != 0;
}

inline bool has_hardware_filter_alarm() {
  std::string t = get_lcd_text4();
  return (t == "Ft" || t == "Fa");
}

inline std::string get_alarm_status_string() {
  std::string t = get_lcd_text4();
  if (t == "Ft") return "Supply filter dirty (Ft)";
  if (t == "Fa") return "Extract filter dirty (Fa)";
  if (t == "Et") return "Supply fan fault (Et)";
  if (t == "Ea") return "Extract fan fault (Ea)";
  if (t == "oO") return "Frost mode active (oO)";
  if (t == "-t-" || t == "t") return "Clock not programmed (-t-)";
  if (t == "EP") return "Air pressure switch tripped (EP)";
  if (t == "E1") return "Exhaust air sensor fault (E1)";
  if (t == "E2") return "Supply air sensor fault (E2)";
  if (t == "E3") return "Extract air sensor fault (E3)";
  if (t == "E4") return "Fresh air intake sensor fault (E4)";
  if (t == "E5") return "Outdoor air sensor fault (E5)";
  return "OK";
}

inline std::string get_display_string() {
  std::string txt = get_lcd_text4();
  char buf[72];
  snprintf(buf, sizeof(buf), "B4=%04X B5=%u Text=\"%s\" (B7=%04X B6=%04X B8=%04X)",
           regs[0x00B4], regs[0x00B5], txt.c_str(),
           regs[0x00B7], regs[0x00B6], regs[0x00B8]);
  return std::string(buf);
}

inline std::string get_clock_string() {
  char buf[48];
  snprintf(buf, sizeof(buf), "20%02u-%02u-%02u %02u:%02u (Day %u)",
           regs[0x00F2] % 100, regs[0x00F3] % 100, regs[0x00F4] % 100,
           regs[0x00F6] % 100, regs[0x00F7] % 100, regs[0x00F5] % 10);
  return std::string(buf);
}

}  // namespace euroair
