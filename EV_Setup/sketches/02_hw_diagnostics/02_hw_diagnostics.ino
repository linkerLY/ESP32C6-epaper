#include <Arduino.h>
#include <OneButton.h>
#include <WiFi.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include <driver/gpio.h>
#include <driver/sdspi_host.h>
#include <driver/sdmmc_host.h>
#include <sdmmc_cmd.h>
#include <esp_vfs_fat.h>
#include <esp_lcd_panel_io.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>

// ---------------- Pin & Address Definitions ----------------
static constexpr gpio_num_t PIN_I2C_SDA   = GPIO_NUM_18;
static constexpr gpio_num_t PIN_I2C_SCL   = GPIO_NUM_8;

static constexpr uint8_t ADDR_TCA9554     = 0x20;
static constexpr uint8_t ADDR_ES8311      = 0x18;
static constexpr uint8_t ADDR_PCF85063    = 0x51;
static constexpr uint8_t ADDR_SHTC3       = 0x70;

static constexpr spi_host_device_t SHARED_SPI_HOST = SPI2_HOST;
static constexpr gpio_num_t PIN_SPI_MISO  = GPIO_NUM_4;
static constexpr gpio_num_t PIN_SPI_MOSI  = GPIO_NUM_5;
static constexpr gpio_num_t PIN_SPI_SCK   = GPIO_NUM_6;
static constexpr gpio_num_t PIN_SD_CS     = GPIO_NUM_3;

static constexpr gpio_num_t PIN_EPD_CS    = GPIO_NUM_7;
static constexpr gpio_num_t PIN_EPD_DC    = GPIO_NUM_15;
static constexpr gpio_num_t PIN_EPD_RST   = GPIO_NUM_11;
static constexpr gpio_num_t PIN_EPD_BUSY  = GPIO_NUM_10;

static constexpr int PIN_BOOT_BTN         = 9;
static constexpr int PIN_PWR_BTN          = 2;

static constexpr int EPD_W = 200;
static constexpr int EPD_H = 200;
static constexpr int EPD_BUF_SIZE = (EPD_W * EPD_H) / 8; // 5000 bytes

// ---------------- Global Handles ----------------
static i2c_master_bus_handle_t g_i2c_bus = nullptr;
static i2c_master_dev_handle_t g_dev_tca = nullptr;
static i2c_master_dev_handle_t g_dev_es8311 = nullptr;
static i2c_master_dev_handle_t g_dev_rtc = nullptr;
static i2c_master_dev_handle_t g_dev_shtc3 = nullptr;

static esp_lcd_panel_io_handle_t g_epd_io = nullptr;
static uint8_t g_epd_buf[EPD_BUF_SIZE];

static adc_oneshot_unit_handle_t g_adc_handle = nullptr;
static adc_cali_handle_t g_adc_cali = nullptr;
static bool g_adc_cali_ok = false;

static OneButton g_boot_btn;
static OneButton g_pwr_btn;

// Summary flags for EPD status display
static bool g_i2c_ok = false;
static bool g_sd_ok = false;
static float g_sd_gb = 0.0f;
static bool g_shtc3_ok = false;
static float g_temp_raw = 0.0f;
static float g_humi_pct = 0.0f;
static float g_vbat_v = 0.0f;
static bool g_rtc_tick_ok = false;
static uint8_t g_rtc_os_flag = 1;
static int g_wifi_cnt = -1;
static int g_ble_cnt = -1;

// ---------------- Waveshare 1.54" Full Refresh LUT ----------------
static const uint8_t WF_Full_1IN54[159] = {
  0x80,0x48,0x40,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x40,0x48,0x80,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x80,0x48,0x40,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x40,0x48,0x80,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0xA,
  0x0,0x0,0x0,0x0,0x0,0x0,0x8,0x1,0x0,0x8,0x1,0x0,0x2,
  0xA,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x22,0x22,0x22,0x22,0x22,0x22,0x0,
  0x0,0x0,0x22,0x17,0x41,0x0,0x32,0x20
};

// ---------------- Minimal 5x7 ASCII Font (0x20..0x5F) ----------------
static const uint8_t FONT5X7[][5] = {
  {0x00,0x00,0x00,0x00,0x00}, // ' ' 0x20
  {0x00,0x00,0x5F,0x00,0x00}, // '!'
  {0x00,0x07,0x00,0x07,0x00}, // '"'
  {0x14,0x7F,0x14,0x7F,0x14}, // '#'
  {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
  {0x23,0x13,0x08,0x64,0x62}, // '%'
  {0x36,0x49,0x55,0x22,0x50}, // '&'
  {0x00,0x05,0x03,0x00,0x00}, // '''
  {0x00,0x1C,0x22,0x41,0x00}, // '('
  {0x00,0x41,0x22,0x1C,0x00}, // ')'
  {0x14,0x08,0x3E,0x08,0x14}, // '*'
  {0x08,0x08,0x3E,0x08,0x08}, // '+'
  {0x00,0x50,0x30,0x00,0x00}, // ','
  {0x08,0x08,0x08,0x08,0x08}, // '-'
  {0x00,0x60,0x60,0x00,0x00}, // '.'
  {0x20,0x10,0x08,0x04,0x02}, // '/'
  {0x3E,0x51,0x49,0x45,0x3E}, // '0'
  {0x00,0x42,0x7F,0x40,0x00}, // '1'
  {0x42,0x61,0x51,0x49,0x46}, // '2'
  {0x21,0x41,0x45,0x4B,0x31}, // '3'
  {0x18,0x14,0x12,0x7F,0x10}, // '4'
  {0x27,0x45,0x45,0x45,0x39}, // '5'
  {0x3C,0x4A,0x49,0x49,0x30}, // '6'
  {0x01,0x71,0x09,0x05,0x03}, // '7'
  {0x36,0x49,0x49,0x49,0x36}, // '8'
  {0x06,0x49,0x49,0x29,0x1E}, // '9'
  {0x00,0x36,0x36,0x00,0x00}, // ':'
  {0x00,0x56,0x36,0x00,0x00}, // ';'
  {0x08,0x14,0x22,0x41,0x00}, // '<'
  {0x14,0x14,0x14,0x14,0x14}, // '='
  {0x00,0x41,0x22,0x14,0x08}, // '>'
  {0x02,0x01,0x51,0x09,0x06}, // '?'
  {0x32,0x49,0x79,0x41,0x3E}, // '@'
  {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
  {0x7F,0x49,0x49,0x49,0x36}, // 'B'
  {0x3E,0x41,0x41,0x41,0x22}, // 'C'
  {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
  {0x7F,0x49,0x49,0x49,0x41}, // 'E'
  {0x7F,0x09,0x09,0x09,0x01}, // 'F'
  {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
  {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
  {0x00,0x41,0x7F,0x41,0x00}, // 'I'
  {0x20,0x40,0x41,0x3F,0x01}, // 'J'
  {0x7F,0x08,0x14,0x22,0x41}, // 'K'
  {0x7F,0x40,0x40,0x40,0x40}, // 'L'
  {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
  {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
  {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
  {0x7F,0x09,0x09,0x09,0x06}, // 'P'
  {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
  {0x7F,0x09,0x19,0x29,0x46}, // 'R'
  {0x46,0x49,0x49,0x49,0x31}, // 'S'
  {0x01,0x01,0x7F,0x01,0x01}, // 'T'
  {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
  {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
  {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
  {0x63,0x14,0x08,0x14,0x63}, // 'X'
  {0x07,0x08,0x70,0x08,0x07}, // 'Y'
  {0x61,0x51,0x49,0x45,0x43}, // 'Z'
  {0x00,0x7F,0x41,0x41,0x00}, // '['
  {0x02,0x04,0x08,0x10,0x20}, // '\'
  {0x00,0x41,0x41,0x7F,0x00}, // ']'
  {0x04,0x02,0x01,0x02,0x04}, // '^'
  {0x40,0x40,0x40,0x40,0x40}, // '_'
};

// ---------------- Helper: I2C ----------------
static esp_err_t i2c_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len) {
  return i2c_master_transmit_receive(dev, &reg, 1, buf, len, 1000);
}

static esp_err_t i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val) {
  uint8_t data[2] = {reg, val};
  return i2c_master_transmit(dev, data, 2, 1000);
}

static int bcd2dec(uint8_t b) {
  return ((b >> 4) * 10) + (b & 0x0F);
}

static uint8_t shtc3_crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      if (crc & 0x80) crc = (uint8_t)((crc << 1) ^ 0x31);
      else crc <<= 1;
    }
  }
  return crc;
}

// ---------------- Drawing Helpers (EPD) ----------------
static void epd_clear(bool white = true) {
  memset(g_epd_buf, white ? 0xFF : 0x00, EPD_BUF_SIZE);
}

static void epd_set_pixel(int x, int y, bool black) {
  if (x < 0 || x >= EPD_W || y < 0 || y >= EPD_H) return;
  int idx = y * 25 + (x >> 3);
  uint8_t mask = (uint8_t)(0x80 >> (x & 7));
  if (black) g_epd_buf[idx] &= (uint8_t)(~mask);
  else g_epd_buf[idx] |= mask;
}

static void epd_fill_rect(int x, int y, int w, int h, bool black) {
  for (int yy = y; yy < y + h; yy++) {
    for (int xx = x; xx < x + w; xx++) {
      epd_set_pixel(xx, yy, black);
    }
  }
}

static void epd_draw_rect(int x, int y, int w, int h, int thickness, bool black) {
  for (int t = 0; t < thickness; t++) {
    for (int xx = x + t; xx < x + w - t; xx++) {
      epd_set_pixel(xx, y + t, black);
      epd_set_pixel(xx, y + h - 1 - t, black);
    }
    for (int yy = y + t; yy < y + h - t; yy++) {
      epd_set_pixel(x + t, yy, black);
      epd_set_pixel(x + w - 1 - t, yy, black);
    }
  }
}

static void epd_draw_char(int x, int y, char c, int scale, bool black) {
  if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
  if (c < 0x20 || c > 0x5F) c = '?';
  const uint8_t *glyph = FONT5X7[c - 0x20];
  for (int col = 0; col < 5; col++) {
    uint8_t bits = glyph[col];
    for (int row = 0; row < 7; row++) {
      if (bits & (1 << row)) {
        epd_fill_rect(x + col * scale, y + row * scale, scale, scale, black);
      }
    }
  }
}

static void epd_draw_text(int x, int y, const char *s, int scale, bool black) {
  int cx = x;
  while (*s) {
    epd_draw_char(cx, y, *s, scale, black);
    cx += 6 * scale;
    s++;
  }
}

// ---------------- EPD Low-Level Driver with BUSY Timeout ----------------
static bool epd_wait_busy(uint32_t timeout_ms, uint32_t *elapsed_out, const char *stage) {
  uint32_t t0 = millis();
  while (gpio_get_level(PIN_EPD_BUSY) == 1) {
    if ((millis() - t0) >= timeout_ms) {
      if (elapsed_out) *elapsed_out = millis() - t0;
      Serial.printf("[EPD] BUSY TIMEOUT (%lu ms) at stage: %s\n",
                    (unsigned long)(millis() - t0), stage);
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  uint32_t dt = millis() - t0;
  if (elapsed_out) *elapsed_out = dt;
  return true;
}

static void epd_cmd(uint8_t cmd) {
  ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(g_epd_io, cmd, nullptr, 0));
}

static void epd_data(uint8_t d) {
  ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(g_epd_io, -1, &d, 1));
}

static void epd_bytes(const uint8_t *buf, size_t len) {
  ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(g_epd_io, -1, buf, len));
}

static void epd_set_window(uint16_t xs, uint16_t ys, uint16_t xe, uint16_t ye) {
  epd_cmd(0x44);
  epd_data((xs >> 3) & 0xFF);
  epd_data((xe >> 3) & 0xFF);
  epd_cmd(0x45);
  epd_data(ys & 0xFF);
  epd_data((ys >> 8) & 0xFF);
  epd_data(ye & 0xFF);
  epd_data((ye >> 8) & 0xFF);
}

static void epd_set_cursor(uint16_t x, uint16_t y) {
  epd_cmd(0x4E);
  epd_data(x & 0xFF);
  epd_cmd(0x4F);
  epd_data(y & 0xFF);
  epd_data((y >> 8) & 0xFF);
}

// ---------------- Test 1: 64KB RAM Verification ----------------
static void test_ram_64k() {
  Serial.println("\n--- [TEST 1] 64KB RAM Alloc & R/W Verify ---");
  const size_t sz = 65536;
  size_t heap_before = ESP.getFreeHeap();
  uint8_t *p = (uint8_t *)heap_caps_malloc(sz, MALLOC_CAP_8BIT);
  if (!p) {
    Serial.printf("[RAM] FAIL: heap_caps_malloc(%u) returned NULL (free_heap=%u)\n",
                  (unsigned)sz, (unsigned)heap_before);
    return;
  }
  size_t heap_during = ESP.getFreeHeap();
  uint32_t err1 = 0, err2 = 0;
  for (size_t i = 0; i < sz; i++) {
    p[i] = (uint8_t)((i * 131u) ^ (i >> 8) ^ 0xA5u);
  }
  for (size_t i = 0; i < sz; i++) {
    uint8_t exp = (uint8_t)((i * 131u) ^ (i >> 8) ^ 0xA5u);
    if (p[i] != exp) err1++;
  }
  for (size_t i = 0; i < sz; i++) {
    p[i] = (uint8_t)(~((i * 131u) ^ (i >> 8) ^ 0xA5u));
  }
  for (size_t i = 0; i < sz; i++) {
    uint8_t exp = (uint8_t)(~((i * 131u) ^ (i >> 8) ^ 0xA5u));
    if (p[i] != exp) err2++;
  }
  heap_caps_free(p);
  size_t heap_after = ESP.getFreeHeap();
  Serial.printf("[RAM] size=%u heap_before=%u heap_during=%u heap_after=%u err_pass1=%lu err_pass2=%lu -> %s\n",
                (unsigned)sz, (unsigned)heap_before, (unsigned)heap_during, (unsigned)heap_after,
                (unsigned long)err1, (unsigned long)err2,
                (err1 == 0 && err2 == 0) ? "PASS" : "FAIL");
}

// ---------------- Test 2: Shared I2C Bus + TCA9554 + ES8311 + RTC + SHTC3 ----------------
static void test_i2c_and_devices() {
  Serial.println("\n--- [TEST 2] Shared I2C Bus & TCA9554 / ES8311 / RTC / SHTC3 ---");
  i2c_master_bus_config_t bus_cfg = {};
  bus_cfg.i2c_port = I2C_NUM_0;
  bus_cfg.sda_io_num = PIN_I2C_SDA;
  bus_cfg.scl_io_num = PIN_I2C_SCL;
  bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
  bus_cfg.glitch_ignore_cnt = 7;
  bus_cfg.flags.enable_internal_pullup = true;
  esp_err_t ret = i2c_new_master_bus(&bus_cfg, &g_i2c_bus);
  Serial.printf("[I2C] i2c_new_master_bus(SDA=%d, SCL=%d) => %s\n",
                (int)PIN_I2C_SDA, (int)PIN_I2C_SCL, esp_err_to_name(ret));
  if (ret != ESP_OK) return;

  Serial.print("[I2C] Initial scan found:");
  int found_cnt = 0;
  for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
    if (i2c_master_probe(g_i2c_bus, addr, 50) == ESP_OK) {
      Serial.printf(" 0x%02X", addr);
      found_cnt++;
    }
  }
  Serial.printf(" (count=%d)\n", found_cnt);

  auto add_dev = [&](uint8_t addr, i2c_master_dev_handle_t *out) -> esp_err_t {
    i2c_device_config_t dcfg = {};
    dcfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dcfg.device_address = addr;
    dcfg.scl_speed_hz = 100000;
    return i2c_master_bus_add_device(g_i2c_bus, &dcfg, out);
  };

  // --- TCA9554 (0x20) ---
  Serial.println("\n[TCA9554 @ 0x20]");
  bool tca_ok = false;
  if (add_dev(ADDR_TCA9554, &g_dev_tca) == ESP_OK) {
    uint8_t r_in = 0, r_out = 0, r_pol = 0, r_cfg = 0;
    esp_err_t e0 = i2c_read_reg(g_dev_tca, 0x00, &r_in, 1);
    esp_err_t e1 = i2c_read_reg(g_dev_tca, 0x01, &r_out, 1);
    esp_err_t e2 = i2c_read_reg(g_dev_tca, 0x02, &r_pol, 1);
    esp_err_t e3 = i2c_read_reg(g_dev_tca, 0x03, &r_cfg, 1);
    Serial.printf("  Before: IN=0x%02X OUT=0x%02X POL=0x%02X CFG=0x%02X (errs=%d,%d,%d,%d)\n",
                  r_in, r_out, r_pol, r_cfg, e0, e1, e2, e3);
    if (e0 == ESP_OK && e1 == ESP_OK && e2 == ESP_OK && e3 == ESP_OK) {
      // Read-modify-write: manage EXIO0(EPD), EXIO1(Audio), EXIO3(PA), EXIO4(LED), EXIO5(PWR_HOLD)
      const uint8_t managed_mask = (1 << 0) | (1 << 1) | (1 << 3) | (1 << 4) | (1 << 5);
      // Set EXIO0=1, EXIO1=1, EXIO3=0 (PA off), EXIO4=0 (LED), EXIO5=1 (PWR hold)
      uint8_t target_out = (r_out & (uint8_t)(~managed_mask)) | (1 << 0) | (1 << 1) | (1 << 5);
      // Config: 0 = output, 1 = input. Clear managed bits to output, preserve others.
      uint8_t target_cfg = r_cfg & (uint8_t)(~managed_mask);

      esp_err_t w1 = i2c_write_reg(g_dev_tca, 0x01, target_out);
      esp_err_t w2 = i2c_write_reg(g_dev_tca, 0x03, target_cfg);
      uint8_t rb_in = 0, rb_out = 0, rb_cfg = 0;
      i2c_read_reg(g_dev_tca, 0x00, &rb_in, 1);
      i2c_read_reg(g_dev_tca, 0x01, &rb_out, 1);
      i2c_read_reg(g_dev_tca, 0x03, &rb_cfg, 1);
      Serial.printf("  Write : target_OUT=0x%02X target_CFG=0x%02X (w=%d,%d)\n",
                    target_out, target_cfg, w1, w2);
      Serial.printf("  Readbk: IN=0x%02X OUT=0x%02X CFG=0x%02X\n", rb_in, rb_out, rb_cfg);
      tca_ok = (w1 == ESP_OK && w2 == ESP_OK && rb_out == target_out && rb_cfg == target_cfg);
      Serial.printf("  Status: %s (EXIO0_EPD=%d EXIO1_AUD=%d EXIO3_PA=%d EXIO4_LED=%d EXIO5_HOLD=%d)\n",
                    tca_ok ? "PASS" : "FAIL",
                    (rb_out >> 0) & 1, (rb_out >> 1) & 1, (rb_out >> 3) & 1,
                    (rb_out >> 4) & 1, (rb_out >> 5) & 1);
      // Brief LED pulse on EXIO4 via read-modify-write
      i2c_write_reg(g_dev_tca, 0x01, target_out | (1 << 4));
      delay(120);
      i2c_write_reg(g_dev_tca, 0x01, target_out);
    }
  }
  // Wait for audio & display power rails enabled by EXIO0/EXIO1
  delay(80);

  // Re-scan after power enable
  Serial.print("[I2C] Post-power scan found:");
  for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
    if (i2c_master_probe(g_i2c_bus, addr, 50) == ESP_OK) {
      Serial.printf(" 0x%02X", addr);
    }
  }
  Serial.println();

  // --- ES8311 (0x18) ---
  Serial.println("\n[ES8311 @ 0x18]");
  bool es_ok = false;
  if (i2c_master_probe(g_i2c_bus, ADDR_ES8311, 50) == ESP_OK && add_dev(ADDR_ES8311, &g_dev_es8311) == ESP_OK) {
    uint8_t id1 = 0, id2 = 0, ver = 0;
    esp_err_t e1 = i2c_read_reg(g_dev_es8311, 0xFD, &id1, 1);
    esp_err_t e2 = i2c_read_reg(g_dev_es8311, 0xFE, &id2, 1);
    esp_err_t e3 = i2c_read_reg(g_dev_es8311, 0xFF, &ver, 1);
    es_ok = (e1 == ESP_OK && e2 == ESP_OK && e3 == ESP_OK && id1 == 0x83 && id2 == 0x11);
    Serial.printf("  ID regs: 0xFD=0x%02X 0xFE=0x%02X 0xFF=0x%02X -> %s\n",
                  id1, id2, ver, es_ok ? "PASS" : "FAIL");
  } else {
    Serial.println("  FAIL: no ACK at 0x18");
  }

  // --- PCF85063 RTC (0x51) - Non-destructive read ---
  Serial.println("\n[PCF85063 RTC @ 0x51] (Non-destructive read, OS flag & time preserved)");
  bool rtc_comm_ok = false;
  if (i2c_master_probe(g_i2c_bus, ADDR_PCF85063, 50) == ESP_OK && add_dev(ADDR_PCF85063, &g_dev_rtc) == ESP_OK) {
    uint8_t r1[11] = {0}, r2[11] = {0};
    esp_err_t e1 = i2c_read_reg(g_dev_rtc, 0x00, r1, sizeof(r1));
    delay(2500);
    esp_err_t e2 = i2c_read_reg(g_dev_rtc, 0x00, r2, sizeof(r2));
    if (e1 == ESP_OK && e2 == ESP_OK) {
      rtc_comm_ok = true;
      uint8_t os1 = (r1[4] >> 7) & 1;
      uint8_t os2 = (r2[4] >> 7) & 1;
      uint8_t stop1 = (r1[0] >> 5) & 1;
      g_rtc_os_flag = os1;
      int s1 = bcd2dec(r1[4] & 0x7F), m1 = bcd2dec(r1[5] & 0x7F), h1 = bcd2dec(r1[6] & 0x3F);
      int d1 = bcd2dec(r1[7] & 0x3F), w1 = bcd2dec(r1[8] & 0x07), mo1 = bcd2dec(r1[9] & 0x1F), y1 = 2000 + bcd2dec(r1[10]);
      int s2 = bcd2dec(r2[4] & 0x7F), m2 = bcd2dec(r2[5] & 0x7F), h2 = bcd2dec(r2[6] & 0x3F);
      int d2 = bcd2dec(r2[7] & 0x3F), w2 = bcd2dec(r2[8] & 0x07), mo2 = bcd2dec(r2[9] & 0x1F), y2 = 2000 + bcd2dec(r2[10]);
      int delta_sec = (s2 - s1 + 60) % 60;
      g_rtc_tick_ok = (delta_sec >= 2 && delta_sec <= 4);

      Serial.printf("  Sample1: %04d-%02d-%02d (w%d) %02d:%02d:%02d | CTRL1=0x%02X CTRL2=0x%02X STOP=%d OS=%d SEC_RAW=0x%02X\n",
                    y1, mo1, d1, w1, h1, m1, s1, r1[0], r1[1], stop1, os1, r1[4]);
      Serial.printf("  Sample2 (+2.5s): %04d-%02d-%02d (w%d) %02d:%02d:%02d | OS=%d delta_sec=%d\n",
                    y2, mo2, d2, w2, h2, m2, s2, os2, delta_sec);
      Serial.printf("  Summary: I2C=PASS | Ticking=%s (delta=%ds) | OS_Flag=%d (%s)\n",
                    g_rtc_tick_ok ? "PASS" : "FAIL", delta_sec, os1,
                    os1 ? "OS=1: oscillator integrity lost / calendar time not trustworthy until set" : "OS=0: oscillator integrity OK");
    } else {
      Serial.printf("  FAIL: read err e1=%d e2=%d\n", e1, e2);
    }
  } else {
    Serial.println("  FAIL: no ACK at 0x51");
  }

  // --- SHTC3 (0x70) ---
  Serial.println("\n[SHTC3 @ 0x70]");
  if (add_dev(ADDR_SHTC3, &g_dev_shtc3) == ESP_OK) {
    uint8_t cmd_wake[2] = {0x35, 0x17};
    uint8_t cmd_id[2]   = {0xEF, 0xC8};
    uint8_t cmd_meas[2] = {0x78, 0x66}; // Normal mode, T first, no clock stretch
    uint8_t cmd_slp[2]  = {0xB0, 0x98};
    esp_err_t ew = i2c_master_transmit(g_dev_shtc3, cmd_wake, 2, 1000);
    delay(5);
    uint8_t id_buf[3] = {0};
    esp_err_t eid = i2c_master_transmit_receive(g_dev_shtc3, cmd_id, 2, id_buf, 3, 1000);
    uint8_t id_crc = shtc3_crc8(id_buf, 2);
    uint16_t sht_id = ((uint16_t)id_buf[0] << 8) | id_buf[1];
    bool id_crc_ok = (eid == ESP_OK && id_crc == id_buf[2]);

    esp_err_t emw = i2c_master_transmit(g_dev_shtc3, cmd_meas, 2, 1000);
    delay(25);
    uint8_t m_buf[6] = {0};
    esp_err_t emr = i2c_master_receive(g_dev_shtc3, m_buf, 6, 1000);
    i2c_master_transmit(g_dev_shtc3, cmd_slp, 2, 1000);

    uint8_t t_crc = shtc3_crc8(&m_buf[0], 2);
    uint8_t h_crc = shtc3_crc8(&m_buf[3], 2);
    bool t_crc_ok = (emr == ESP_OK && t_crc == m_buf[2]);
    bool h_crc_ok = (emr == ESP_OK && h_crc == m_buf[5]);
    uint16_t raw_t = ((uint16_t)m_buf[0] << 8) | m_buf[1];
    uint16_t raw_h = ((uint16_t)m_buf[3] << 8) | m_buf[4];
    float temp_raw = 175.0f * (float)raw_t / 65536.0f - 45.0f;
    float temp_ws_comp = temp_raw - 6.0f; // Waveshare SHTC3_PETP_NUM = 6
    float humi = 100.0f * (float)raw_h / 65536.0f;

    g_shtc3_ok = (ew == ESP_OK && id_crc_ok && emw == ESP_OK && t_crc_ok && h_crc_ok);
    g_temp_raw = temp_raw;
    g_humi_pct = humi;

    Serial.printf("  Wake=%s | ID=0x%04X (CRC %s: calc=0x%02X rx=0x%02X, mask0807=%s)\n",
                  esp_err_to_name(ew), sht_id, id_crc_ok ? "OK" : "ERR", id_crc, id_buf[2],
                  ((sht_id & 0x083F) == 0x0807) ? "MATCH" : "MISMATCH");
    Serial.printf("  Raw: T=0x%04X (CRC %s) RH=0x%04X (CRC %s)\n",
                  raw_t, t_crc_ok ? "OK" : "ERR", raw_h, h_crc_ok ? "OK" : "ERR");
    Serial.printf("  Temp(datasheet)=%.2f C | Temp(Waveshare -6C offset)=%.2f C | RH=%.2f %% -> %s\n",
                  temp_raw, temp_ws_comp, humi, g_shtc3_ok ? "PASS" : "FAIL");
  }

  g_i2c_ok = (tca_ok && es_ok && rtc_comm_ok && g_shtc3_ok);
}

// ---------------- Test 3: Wi-Fi Scan ----------------
static void test_wifi_scan() {
  Serial.println("\n--- [TEST 3] Wi-Fi Scan (STA, no connect) ---");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  delay(100);
  int n = WiFi.scanNetworks(false, true);
  g_wifi_cnt = n;
  Serial.printf("[WIFI] scanNetworks => %d networks found -> %s\n", n, (n >= 0) ? "PASS" : "FAIL");
  int show = (n > 10) ? 10 : n;
  for (int i = 0; i < show; i++) {
    Serial.printf("  #%02d RSSI=%4d dBm Ch=%2d Auth=%d SSID='%s'\n",
                  i + 1, WiFi.RSSI(i), WiFi.channel(i), (int)WiFi.encryptionType(i),
                  WiFi.SSID(i).c_str());
  }
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF);
}

// ---------------- Test 4: BLE Scan (no deinit(true)) ----------------
static void test_ble_scan() {
  Serial.println("\n--- [TEST 4] BLE Scan (3s, keeping controller initialized) ---");
  BLEDevice::init("C6-Diag");
  BLEScan *pScan = BLEDevice::getScan();
  pScan->setActiveScan(true);
  pScan->setInterval(100);
  pScan->setWindow(80);
  BLEScanResults *results = pScan->start(3, false);
  if (results) {
    int cnt = results->getCount();
    g_ble_cnt = cnt;
    Serial.printf("[BLE] Discovered %d devices -> PASS\n", cnt);
    int show = (cnt > 10) ? 10 : cnt;
    for (int i = 0; i < show; i++) {
      BLEAdvertisedDevice dev = results->getDevice(i);
      Serial.printf("  #%02d Addr=%s RSSI=%4d Name='%s'\n",
                    i + 1, dev.getAddress().toString().c_str(),
                    dev.getRSSI(), dev.getName().c_str());
    }
    pScan->stop();
    pScan->clearResults();
  } else {
    Serial.println("[BLE] FAIL: scan results NULL");
  }
  Serial.println("[BLE] NOTE: Skipped BLEDevice::deinit(true) per Arduino-ESP32 3.3.0 controller release heap limitation.");
}

// ---------------- Test 5: Shared SPI -> TF Card FIRST, then e-Paper ----------------
static void test_spi_sd_and_epd() {
  Serial.println("\n--- [TEST 5] Shared SPI: TF Card (Mount/Sector/Dir) + e-Paper 200x200 ---");

  // Configure chip selects HIGH before initializing shared SPI bus
  gpio_config_t cs_cfg = {};
  cs_cfg.mode = GPIO_MODE_OUTPUT;
  cs_cfg.pin_bit_mask = (1ULL << PIN_SD_CS) | (1ULL << PIN_EPD_CS) | (1ULL << PIN_EPD_DC) | (1ULL << PIN_EPD_RST);
  cs_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&cs_cfg);
  gpio_set_level(PIN_SD_CS, 1);
  gpio_set_level(PIN_EPD_CS, 1);
  gpio_set_level(PIN_EPD_DC, 0);
  gpio_set_level(PIN_EPD_RST, 1);

  gpio_config_t busy_cfg = {};
  busy_cfg.mode = GPIO_MODE_INPUT;
  busy_cfg.pin_bit_mask = (1ULL << PIN_EPD_BUSY);
  busy_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
  busy_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
  gpio_config(&busy_cfg);

  spi_bus_config_t bus_cfg = {};
  bus_cfg.miso_io_num = PIN_SPI_MISO;
  bus_cfg.mosi_io_num = PIN_SPI_MOSI;
  bus_cfg.sclk_io_num = PIN_SPI_SCK;
  bus_cfg.quadwp_io_num = -1;
  bus_cfg.quadhd_io_num = -1;
  bus_cfg.max_transfer_sz = 40000;
  esp_err_t ret = spi_bus_initialize(SHARED_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
  Serial.printf("[SPI] spi_bus_initialize(SPI2, MISO=%d, MOSI=%d, SCK=%d) => %s\n",
                (int)PIN_SPI_MISO, (int)PIN_SPI_MOSI, (int)PIN_SPI_SCK, esp_err_to_name(ret));
  if (ret != ESP_OK) return;

  // --- 5A: TF Card FIRST (before any EPD commands) ---
  Serial.println("\n[TF_CARD] Mounting /sdcard (format_if_mount_failed=false, up to 3 attempts)");
  sdmmc_card_t *card = nullptr;
  esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {};
  mount_cfg.format_if_mount_failed = false;
  mount_cfg.max_files = 5;
  mount_cfg.allocation_unit_size = 512;

  const int freqs_khz[3] = {10000, 4000, 1000};
  esp_err_t sd_err = ESP_FAIL;
  for (int attempt = 0; attempt < 3; attempt++) {
    gpio_set_level(PIN_EPD_CS, 1);
    gpio_set_level(PIN_SD_CS, 1);
    delay(50);

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SHARED_SPI_HOST;
    host.max_freq_khz = freqs_khz[attempt];

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = PIN_SD_CS;
    slot_cfg.host_id = SHARED_SPI_HOST;

    Serial.printf("  Attempt %d (max_freq=%d kHz)...\n", attempt + 1, freqs_khz[attempt]);
    sd_err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot_cfg, &mount_cfg, &card);
    if (sd_err == ESP_OK && card != nullptr) {
      break;
    }
    Serial.printf("  Attempt %d failed: %s\n", attempt + 1, esp_err_to_name(sd_err));
    delay(250);
  }

  if (sd_err == ESP_OK && card != nullptr) {
    g_sd_ok = true;
    uint64_t total_bytes = (uint64_t)card->csd.capacity * (uint64_t)card->csd.sector_size;
    g_sd_gb = (float)((double)total_bytes / (1024.0 * 1024.0 * 1024.0));
    Serial.printf("[TF_CARD] MOUNT PASS: name='%s' capacity=%.2f GB (%llu bytes, %lu sectors x %u B) freq=%lu kHz\n",
                  card->cid.name, g_sd_gb, (unsigned long long)total_bytes,
                  (unsigned long)card->csd.capacity, (unsigned)card->csd.sector_size,
                  (unsigned long)card->max_freq_khz);

    // Raw sector 0 read test (read-only)
    uint8_t sec0[512] = {0};
    esp_err_t rsec = sdmmc_read_sectors(card, sec0, 0, 1);
    if (rsec == ESP_OK) {
      Serial.printf("[TF_CARD] Sector0 read PASS: sig=0x%02X 0x%02X (%s), first8=%02X %02X %02X %02X %02X %02X %02X %02X\n",
                    sec0[510], sec0[511],
                    (sec0[510] == 0x55 && sec0[511] == 0xAA) ? "MBR/VBR_VALID" : "NON_STD_SIG",
                    sec0[0], sec0[1], sec0[2], sec0[3], sec0[4], sec0[5], sec0[6], sec0[7]);
    } else {
      Serial.printf("[TF_CARD] Sector0 read FAIL: %s\n", esp_err_to_name(rsec));
    }

    // Enumerate root directory (read-only)
    DIR *dir = opendir("/sdcard");
    if (dir) {
      Serial.println("[TF_CARD] Root directory entries (/sdcard):");
      int idx = 0;
      struct dirent *ent;
      while ((ent = readdir(dir)) != nullptr) {
        char fullpath[300];
        snprintf(fullpath, sizeof(fullpath), "/sdcard/%s", ent->d_name);
        struct stat st;
        long fsize = -1;
        bool is_dir = (ent->d_type == DT_DIR);
        if (stat(fullpath, &st) == 0) {
          fsize = (long)st.st_size;
          is_dir = S_ISDIR(st.st_mode);
        }
        if (idx < 30) {
          Serial.printf("  [%02d] %-6s %-32s %ld bytes\n", idx + 1, is_dir ? "<DIR>" : "<FILE>", ent->d_name, fsize);
        }
        idx++;
      }
      closedir(dir);
      Serial.printf("[TF_CARD] Directory enum PASS: total %d entries\n", idx);
    } else {
      Serial.println("[TF_CARD] Directory enum FAIL: opendir(/sdcard) returned NULL");
    }

    esp_vfs_fat_sdcard_unmount("/sdcard", card);
    card = nullptr;
    gpio_set_level(PIN_SD_CS, 1);
  } else {
    g_sd_ok = false;
    Serial.printf("[TF_CARD] NOT MOUNTED after 3 attempts (last err=%s). Card absent or SPI init failed.\n",
                  esp_err_to_name(sd_err));
  }

  // --- 5B: Battery ADC read before drawing EPD so value can be shown on screen ---
  Serial.println("\n--- [TEST 6] Battery ADC (GPIO0) ---");
  adc_oneshot_unit_init_cfg_t adc_init = {};
  adc_init.unit_id = ADC_UNIT_1;
  if (adc_oneshot_new_unit(&adc_init, &g_adc_handle) == ESP_OK) {
    adc_oneshot_chan_cfg_t ch_cfg = {};
    ch_cfg.bitwidth = ADC_BITWIDTH_12;
    ch_cfg.atten = ADC_ATTEN_DB_12;
    adc_oneshot_config_channel(g_adc_handle, ADC_CHANNEL_0, &ch_cfg);

    adc_cali_curve_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = ADC_UNIT_1;
    cali_cfg.atten = ADC_ATTEN_DB_12;
    cali_cfg.bitwidth = ADC_BITWIDTH_12;
    g_adc_cali_ok = (adc_cali_create_scheme_curve_fitting(&cali_cfg, &g_adc_cali) == ESP_OK);

    long raw_sum = 0, mv_sum = 0;
    for (int i = 0; i < 16; i++) {
      int raw = 0, mv = 0;
      adc_oneshot_read(g_adc_handle, ADC_CHANNEL_0, &raw);
      raw_sum += raw;
      if (g_adc_cali_ok) {
        adc_cali_raw_to_voltage(g_adc_cali, raw, &mv);
        mv_sum += mv;
      }
      delay(5);
    }
    int raw_avg = (int)(raw_sum / 16);
    int mv_avg = g_adc_cali_ok ? (int)(mv_sum / 16) : 0;
    g_vbat_v = (float)mv_avg * 2.0f / 1000.0f;
    Serial.printf("[ADC] GPIO0 raw_avg=%d pin_mv=%d (cali=%s) -> VBAT_est=%.3f V\n",
                  raw_avg, mv_avg, g_adc_cali_ok ? "OK" : "NO", g_vbat_v);
    Serial.println("[ADC] CAVEAT: Without battery connected, USB power can still yield ~4.15V; confirm physical battery connection.");
  }

  // --- 5C: e-Paper 200x200 Init & Pattern Draw ---
  Serial.println("\n[EPD] Initializing 1.54\" 200x200 e-Paper (confirming EXIO0=1 first)");
  if (g_dev_tca) {
    uint8_t tca_out = 0;
    i2c_read_reg(g_dev_tca, 0x01, &tca_out, 1);
    Serial.printf("[EPD] TCA9554 OUT=0x%02X -> EXIO0(EPD_PWR)=%d\n", tca_out, tca_out & 1);
  }

  esp_lcd_panel_io_spi_config_t io_cfg = {};
  io_cfg.dc_gpio_num = PIN_EPD_DC;
  io_cfg.cs_gpio_num = PIN_EPD_CS;
  io_cfg.pclk_hz = 10 * 1000 * 1000;
  io_cfg.lcd_cmd_bits = 8;
  io_cfg.lcd_param_bits = 8;
  io_cfg.spi_mode = 0;
  io_cfg.trans_queue_depth = 2;
  esp_err_t io_err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SHARED_SPI_HOST, &io_cfg, &g_epd_io);
  Serial.printf("[EPD] esp_lcd_new_panel_io_spi => %s\n", esp_err_to_name(io_err));
  if (io_err != ESP_OK) return;

  // Hardware reset
  gpio_set_level(PIN_EPD_RST, 1);
  delay(50);
  gpio_set_level(PIN_EPD_RST, 0);
  delay(20);
  gpio_set_level(PIN_EPD_RST, 1);
  delay(50);

  uint32_t t_busy1 = 0, t_busy2 = 0, t_busy3 = 0, t_busy4 = 0, t_busy5 = 0;
  bool ok = true;
  ok &= epd_wait_busy(3000, &t_busy1, "HW_RESET");
  epd_cmd(0x12); // SWRESET
  ok &= epd_wait_busy(3000, &t_busy2, "SW_RESET");

  epd_cmd(0x01); epd_data(0xC7); epd_data(0x00); epd_data(0x01);
  epd_cmd(0x11); epd_data(0x01);
  epd_set_window(0, EPD_W - 1, EPD_H - 1, 0);
  epd_cmd(0x3C); epd_data(0x01);
  epd_cmd(0x18); epd_data(0x80);
  epd_cmd(0x22); epd_data(0xB1);
  epd_cmd(0x20);
  epd_set_cursor(0, EPD_H - 1);
  ok &= epd_wait_busy(3000, &t_busy3, "LOAD_TEMP_WF");

  // Set Full LUT
  epd_cmd(0x32);
  epd_bytes(WF_Full_1IN54, 153);
  ok &= epd_wait_busy(3000, &t_busy4, "SET_LUT");
  epd_cmd(0x3F); epd_data(WF_Full_1IN54[153]);
  epd_cmd(0x03); epd_data(WF_Full_1IN54[154]);
  epd_cmd(0x04); epd_data(WF_Full_1IN54[155]); epd_data(WF_Full_1IN54[156]); epd_data(WF_Full_1IN54[157]);
  epd_cmd(0x2C); epd_data(WF_Full_1IN54[158]);

  // Draw diagnostic pattern: Border + Title + Summary + Checkerboard
  epd_clear(true);
  epd_draw_rect(0, 0, EPD_W, EPD_H, 2, true);      // Outer 2px border
  epd_draw_rect(4, 4, EPD_W - 8, 22, 1, true);     // Title box
  epd_fill_rect(5, 5, EPD_W - 10, 20, true);       // Solid black header bar
  epd_draw_text(16, 11, "ESP32-C6 EPD 1.54", 1, false); // White text on black bar

  char line1[32], line2[32], line3[32];
  snprintf(line1, sizeof(line1), "I2C:%s SD:%s", g_i2c_ok ? "OK" : "ERR", g_sd_ok ? "OK" : "NO");
  snprintf(line2, sizeof(line2), "T:%.1fC RH:%.1f%%", g_temp_raw, g_humi_pct);
  snprintf(line3, sizeof(line3), "WF:%d BLE:%d V:%.2f", g_wifi_cnt, g_ble_cnt, g_vbat_v);
  epd_draw_text(8, 32, line1, 1, true);
  epd_draw_text(8, 44, line2, 1, true);
  epd_draw_text(8, 56, line3, 1, true);
  epd_draw_text(8, 68, "CHECKERBOARD 16X16:", 1, true);

  // Checkerboard in lower half: x=8..191 (184px), y=80..175 (96px), 16x16 tiles
  const int cb_x = 12, cb_y = 82, tile = 16;
  for (int row = 0; row < 6; row++) {
    for (int col = 0; col < 11; col++) {
      if (((row + col) & 1) == 0) {
        epd_fill_rect(cb_x + col * tile, cb_y + row * tile, tile, tile, true);
      }
    }
  }
  epd_draw_rect(cb_x - 1, cb_y - 1, 11 * tile + 2, 6 * tile + 2, 1, true);
  epd_draw_text(14, 184, "PRESS BOOT / PWR", 1, true);

  // Send framebuffer & trigger full update
  epd_cmd(0x24);
  epd_bytes(g_epd_buf, EPD_BUF_SIZE);
  epd_cmd(0x22);
  epd_data(0xC7);
  epd_cmd(0x20);
  ok &= epd_wait_busy(6000, &t_busy5, "FULL_REFRESH");

  Serial.printf("[EPD] BUSY waits (ms): hw_rst=%lu sw_rst=%lu wf=%lu lut=%lu refresh=%lu -> %s\n",
                (unsigned long)t_busy1, (unsigned long)t_busy2, (unsigned long)t_busy3,
                (unsigned long)t_busy4, (unsigned long)t_busy5,
                ok ? "CMD_AND_BUSY_OK (visual confirmation required)" : "BUSY_TIMEOUT");
}

// ---------------- Test 7: Buttons (BOOT / PWR) ----------------
static void setup_buttons() {
  Serial.println("\n--- [TEST 7] BOOT (GPIO9) & PWR (GPIO2) Buttons (OneButton 2.6.2) ---");
  g_boot_btn.setup(PIN_BOOT_BTN, INPUT_PULLUP, true);
  g_pwr_btn.setup(PIN_PWR_BTN, INPUT_PULLUP, true);
  g_boot_btn.setDebounceMs(30);
  g_pwr_btn.setDebounceMs(30);

  g_boot_btn.attachClick([]() {
    Serial.printf("[BTN] BOOT CLICK @ %lu ms\n", (unsigned long)millis());
  });
  g_boot_btn.attachDoubleClick([]() {
    Serial.printf("[BTN] BOOT DOUBLE_CLICK @ %lu ms\n", (unsigned long)millis());
  });
  g_boot_btn.attachLongPressStart([]() {
    Serial.printf("[BTN] BOOT LONG_PRESS @ %lu ms\n", (unsigned long)millis());
  });

  g_pwr_btn.attachClick([]() {
    Serial.printf("[BTN] PWR CLICK @ %lu ms\n", (unsigned long)millis());
  });
  g_pwr_btn.attachDoubleClick([]() {
    Serial.printf("[BTN] PWR DOUBLE_CLICK @ %lu ms\n", (unsigned long)millis());
  });
  g_pwr_btn.attachLongPressStart([]() {
    Serial.printf("[BTN] PWR LONG_PRESS @ %lu ms\n", (unsigned long)millis());
  });

  Serial.printf("[BTN] Initial levels: BOOT(GPIO9)=%d PWR(GPIO2)=%d (1=released, 0=pressed)\n",
                digitalRead(PIN_BOOT_BTN), digitalRead(PIN_PWR_BTN));
  Serial.println("[BTN] Ready: press BOOT or PWR to verify debounced events.");
}

static uint32_t g_last_hb = 0;
static int g_last_boot_raw = 1;
static int g_last_pwr_raw = 1;
static uint32_t g_last_boot_chg = 0;
static uint32_t g_last_pwr_chg = 0;

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && (millis() - t0) < 3000) delay(10);
  delay(200);

  Serial.println("\n========================================================");
  Serial.println("[DIAG] ESP32-C6-ePaper-1.54 Hardware Diagnostics Suite");
  Serial.println("========================================================");

  test_ram_64k();
  test_i2c_and_devices();
  test_wifi_scan();
  test_ble_scan();
  test_spi_sd_and_epd();
  setup_buttons();

  g_last_boot_raw = digitalRead(PIN_BOOT_BTN);
  g_last_pwr_raw = digitalRead(PIN_PWR_BTN);
  g_last_hb = millis();
  Serial.println("\n[DIAG] ALL_AUTOMATED_TESTS_DONE (listening for BOOT/PWR buttons)");
}

void loop() {
  g_boot_btn.tick();
  g_pwr_btn.tick();

  // Also log debounced raw state transitions (30ms)
  uint32_t now = millis();
  int b = digitalRead(PIN_BOOT_BTN);
  if (b != g_last_boot_raw && (now - g_last_boot_chg) > 30) {
    g_last_boot_raw = b;
    g_last_boot_chg = now;
    Serial.printf("[BTN_EDGE] BOOT(GPIO9) -> %s @ %lu ms\n", b == 0 ? "PRESSED" : "RELEASED", (unsigned long)now);
  }
  int p = digitalRead(PIN_PWR_BTN);
  if (p != g_last_pwr_raw && (now - g_last_pwr_chg) > 30) {
    g_last_pwr_raw = p;
    g_last_pwr_chg = now;
    Serial.printf("[BTN_EDGE] PWR(GPIO2) -> %s @ %lu ms\n", p == 0 ? "PRESSED" : "RELEASED", (unsigned long)now);
  }

  if (now - g_last_hb >= 10000) {
    g_last_hb = now;
    Serial.printf("[DIAG_HB] uptime_ms=%lu free_heap=%lu BOOT=%d PWR=%d\n",
                  (unsigned long)now, (unsigned long)ESP.getFreeHeap(), b, p);
  }
  delay(5);
}
