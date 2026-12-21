#include <Arduino.h>
#include <OneButton.h>
#include "app_types.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

#include <esp_heap_caps.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include <driver/gpio.h>
#include <driver/sdspi_host.h>
#include <driver/sdmmc_host.h>
#include <sdmmc_cmd.h>
#include <esp_vfs_fat.h>
#include <esp_lcd_panel_io.h>

extern "C" {
#include "src/codec_board/codec_board.h"
#include "src/codec_board/codec_init.h"
#include "src/esp_codec_dev/include/esp_codec_dev.h"
}

// ---------------- Hardware Pin Definitions ----------------
static constexpr gpio_num_t PIN_I2C_SDA   = GPIO_NUM_18;
static constexpr gpio_num_t PIN_I2C_SCL   = GPIO_NUM_8;
static constexpr uint8_t    ADDR_TCA9554  = 0x20;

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
static constexpr int EPD_BUF_SIZE = (EPD_W * EPD_H) / 8;

static constexpr uint32_t AUDIO_SAMPLE_RATE = 16000;
static constexpr uint16_t AUDIO_BITS        = 16;
static constexpr size_t   CHUNK_FRAMES      = 512; // 32 ms per chunk at 16 kHz

// ---------------- Global Handles & State ----------------
static i2c_master_bus_handle_t g_i2c_bus = nullptr;
static i2c_master_dev_handle_t g_dev_tca = nullptr;
static SemaphoreHandle_t g_i2c_mutex = nullptr;
static SemaphoreHandle_t g_spi_mutex = nullptr;

static esp_lcd_panel_io_handle_t g_epd_io = nullptr;
static uint8_t g_epd_buf[EPD_BUF_SIZE];
static bool g_epd_ready = false;

static sdmmc_card_t *g_sd_card = nullptr;
static bool g_sd_mounted = false;

static esp_codec_dev_handle_t g_play_dev = nullptr;
static esp_codec_dev_handle_t g_rec_dev  = nullptr;

static OneButton g_boot_btn;
static OneButton g_pwr_btn;

static float g_mic_gain_db = 35.0f;
static int   g_spk_vol_pct = 70;

// Fallback RAM buffer only used if no TF card is inserted (4 seconds mono = 128 KB)
static int16_t *g_ram_pcm = nullptr;
static size_t   g_ram_pcm_cap_samples = 0;
static size_t   g_ram_pcm_len_samples = 0;

static volatile AudioState g_state = AudioState::IDLE;
static volatile bool g_stop_requested = false;
static volatile bool g_rec_stop_requested = false;

static QueueHandle_t g_audio_cmd_q = nullptr;
static QueueHandle_t g_ui_q = nullptr;

// ---------------- Waveshare LUTs ----------------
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

static const uint8_t WF_PARTIAL_1IN54[159] = {
  0x0,0x40,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x80,0x80,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x40,0x40,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x80,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0xF,0x0,0x0,0x0,0x0,0x0,0x0,0x1,0x1,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
  0x22,0x22,0x22,0x22,0x22,0x22,0x0,0x0,0x0,0x02,
  0x17,0x41,0xB0,0x32,0x28
};

static const uint8_t FONT5X7[][5] = {
  {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00},
  {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62},
  {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1C,0x22,0x41,0x00},
  {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
  {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00},
  {0x20,0x10,0x08,0x04,0x02}, {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
  {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10},
  {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
  {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00},
  {0x00,0x56,0x36,0x00,0x00}, {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14},
  {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, {0x32,0x49,0x79,0x41,0x3E},
  {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
  {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
  {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
  {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
  {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
  {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
  {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
  {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
  {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00},
  {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04},
  {0x40,0x40,0x40,0x40,0x40}
};

// ---------------- TCA9554 Read-Modify-Write Helper ----------------
static esp_err_t tca_set_pin(uint8_t bit_index, bool high) {
  if (!g_dev_tca) return ESP_ERR_INVALID_STATE;
  xSemaphoreTake(g_i2c_mutex, portMAX_DELAY);
  uint8_t reg_out = 0x01, val = 0;
  esp_err_t err = i2c_master_transmit_receive(g_dev_tca, &reg_out, 1, &val, 1, 1000);
  if (err == ESP_OK) {
    if (high) val |= (uint8_t)(1u << bit_index);
    else      val &= (uint8_t)(~(1u << bit_index));
    uint8_t buf[2] = {0x01, val};
    err = i2c_master_transmit(g_dev_tca, buf, 2, 1000);
  }
  xSemaphoreGive(g_i2c_mutex);
  return err;
}

static void set_pa_enable(bool enable) {
  esp_err_t err = tca_set_pin(3, enable); // EXIO3 = Speaker PA Enable
  Serial.printf("[PA] EXIO3 -> %s (%s)\n", enable ? "ON" : "OFF", esp_err_to_name(err));
}

// ---------------- EPD Helpers ----------------
static void epd_clear(bool white = true) { memset(g_epd_buf, white ? 0xFF : 0x00, EPD_BUF_SIZE); }

static void epd_set_pixel(int x, int y, bool black) {
  if (x < 0 || x >= EPD_W || y < 0 || y >= EPD_H) return;
  int idx = y * 25 + (x >> 3);
  uint8_t mask = (uint8_t)(0x80 >> (x & 7));
  if (black) g_epd_buf[idx] &= (uint8_t)(~mask);
  else       g_epd_buf[idx] |= mask;
}

static void epd_fill_rect(int x, int y, int w, int h, bool black) {
  for (int yy = y; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++)
      epd_set_pixel(xx, yy, black);
}

static void epd_draw_rect(int x, int y, int w, int h, int t, bool black) {
  for (int i = 0; i < t; i++) {
    for (int xx = x + i; xx < x + w - i; xx++) {
      epd_set_pixel(xx, y + i, black);
      epd_set_pixel(xx, y + h - 1 - i, black);
    }
    for (int yy = y + i; yy < y + h - i; yy++) {
      epd_set_pixel(x + i, yy, black);
      epd_set_pixel(x + w - 1 - i, yy, black);
    }
  }
}

static void epd_draw_text(int x, int y, const char *s, int scale, bool black) {
  int cx = x;
  while (*s) {
    char c = *s++;
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 0x20 || c > 0x5F) c = '?';
    const uint8_t *g = FONT5X7[c - 0x20];
    for (int col = 0; col < 5; col++) {
      for (int row = 0; row < 7; row++) {
        if (g[col] & (1 << row)) {
          epd_fill_rect(cx + col * scale, y + row * scale, scale, scale, black);
        }
      }
    }
    cx += 6 * scale;
  }
}

static bool epd_wait_busy(uint32_t timeout_ms) {
  uint32_t t0 = millis();
  while (gpio_get_level(PIN_EPD_BUSY) == 1) {
    if ((millis() - t0) >= timeout_ms) {
      Serial.printf("[EPD] BUSY timeout (%lu ms)\n", (unsigned long)(millis() - t0));
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return true;
}

static void epd_cmd(uint8_t c) { esp_lcd_panel_io_tx_param(g_epd_io, c, nullptr, 0); }
static void epd_data(uint8_t d) { esp_lcd_panel_io_tx_param(g_epd_io, -1, &d, 1); }
static void epd_bytes(const uint8_t *b, size_t n) { esp_lcd_panel_io_tx_color(g_epd_io, -1, b, n); }

static void epd_set_lut(const uint8_t *lut) {
  epd_cmd(0x32); epd_bytes(lut, 153); epd_wait_busy(3000);
  epd_cmd(0x3F); epd_data(lut[153]);
  epd_cmd(0x03); epd_data(lut[154]);
  epd_cmd(0x04); epd_data(lut[155]); epd_data(lut[156]); epd_data(lut[157]);
  epd_cmd(0x2C); epd_data(lut[158]);
}

static void epd_init_full_and_partial() {
  esp_lcd_panel_io_spi_config_t io_cfg = {};
  io_cfg.dc_gpio_num = PIN_EPD_DC;
  io_cfg.cs_gpio_num = PIN_EPD_CS;
  io_cfg.pclk_hz = 10 * 1000 * 1000;
  io_cfg.lcd_cmd_bits = 8;
  io_cfg.lcd_param_bits = 8;
  io_cfg.spi_mode = 0;
  io_cfg.trans_queue_depth = 2;
  if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SHARED_SPI_HOST, &io_cfg, &g_epd_io) != ESP_OK) {
    return;
  }

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  gpio_set_level(PIN_EPD_RST, 1); vTaskDelay(pdMS_TO_TICKS(50));
  gpio_set_level(PIN_EPD_RST, 0); vTaskDelay(pdMS_TO_TICKS(20));
  gpio_set_level(PIN_EPD_RST, 1); vTaskDelay(pdMS_TO_TICKS(50));
  epd_wait_busy(3000);
  epd_cmd(0x12); epd_wait_busy(3000);
  epd_cmd(0x01); epd_data(0xC7); epd_data(0x00); epd_data(0x01);
  epd_cmd(0x11); epd_data(0x01);
  epd_cmd(0x44); epd_data(0); epd_data((EPD_W - 1) >> 3);
  epd_cmd(0x45); epd_data((EPD_H - 1) & 0xFF); epd_data((EPD_H - 1) >> 8); epd_data(0); epd_data(0);
  epd_cmd(0x3C); epd_data(0x01);
  epd_cmd(0x18); epd_data(0x80);
  epd_cmd(0x22); epd_data(0xB1); epd_cmd(0x20);
  epd_cmd(0x4E); epd_data(0);
  epd_cmd(0x4F); epd_data((EPD_H - 1) & 0xFF); epd_data((EPD_H - 1) >> 8);
  epd_wait_busy(3000);
  epd_set_lut(WF_Full_1IN54);

  // Base white image
  epd_clear(true);
  epd_cmd(0x24); epd_bytes(g_epd_buf, EPD_BUF_SIZE);
  epd_cmd(0x26); epd_bytes(g_epd_buf, EPD_BUF_SIZE);
  epd_cmd(0x22); epd_data(0xC7); epd_cmd(0x20);
  epd_wait_busy(5000);

  // Switch to partial refresh mode for quick status updates
  gpio_set_level(PIN_EPD_RST, 1); vTaskDelay(pdMS_TO_TICKS(20));
  gpio_set_level(PIN_EPD_RST, 0); vTaskDelay(pdMS_TO_TICKS(10));
  gpio_set_level(PIN_EPD_RST, 1); vTaskDelay(pdMS_TO_TICKS(20));
  epd_wait_busy(3000);
  epd_set_lut(WF_PARTIAL_1IN54);
  epd_cmd(0x37);
  uint8_t p37[10] = {0,0,0,0,0,0x40,0,0,0,0};
  for (int i = 0; i < 10; i++) epd_data(p37[i]);
  epd_cmd(0x3C); epd_data(0x80);
  epd_cmd(0x22); epd_data(0xC0); epd_cmd(0x20);
  epd_wait_busy(3000);
  xSemaphoreGive(g_spi_mutex);
  g_epd_ready = true;
}

static void post_ui(const char *title, const char *l1, const char *l2, const char *l3, const char *l4) {
  if (!g_ui_q) return;
  UiStatus st = {};
  snprintf(st.title, sizeof(st.title), "%s", title ? title : "");
  snprintf(st.line1, sizeof(st.line1), "%s", l1 ? l1 : "");
  snprintf(st.line2, sizeof(st.line2), "%s", l2 ? l2 : "");
  snprintf(st.line3, sizeof(st.line3), "%s", l3 ? l3 : "");
  snprintf(st.line4, sizeof(st.line4), "%s", l4 ? l4 : "");
  xQueueOverwrite(g_ui_q, &st);
}

static void DisplayTask(void *arg) {
  UiStatus st;
  while (true) {
    if (xQueueReceive(g_ui_q, &st, portMAX_DELAY) == pdTRUE) {
      if (!g_epd_ready) continue;
      // Avoid contending with active SD writes on shared SPI if possible; mutex serializes cleanly
      xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
      epd_clear(true);
      epd_draw_rect(0, 0, EPD_W, EPD_H, 2, true);
      epd_fill_rect(4, 4, EPD_W - 8, 24, true);
      epd_draw_text(10, 12, "MIC/SPK AUDIO TEST", 1, false);

      epd_draw_rect(6, 34, EPD_W - 12, 28, 1, true);
      epd_draw_text(12, 41, st.title, 2, true);

      epd_draw_text(8, 72,  st.line1, 1, true);
      epd_draw_text(8, 88,  st.line2, 1, true);
      epd_draw_text(8, 104, st.line3, 1, true);
      epd_draw_text(8, 120, st.line4, 1, true);

      epd_draw_rect(6, 142, EPD_W - 12, 50, 1, true);
      epd_draw_text(10, 148, "BOOT: REC / PLAY", 1, true);
      epd_draw_text(10, 162, "PWR : 5S LOG SWEEP", 1, true);
      epd_draw_text(10, 176, "ANY : STOP PLAY", 1, true);

      epd_cmd(0x24);
      epd_bytes(g_epd_buf, EPD_BUF_SIZE);
      epd_cmd(0x22);
      epd_data(0xCF);
      epd_cmd(0x20);
      epd_wait_busy(3000);
      xSemaphoreGive(g_spi_mutex);
    }
  }
}

// ---------------- WAV Header Helper ----------------
static void fill_wav_header(WavHeader *h, uint32_t sample_rate, uint16_t channels, uint16_t bits, uint32_t data_bytes) {
  memcpy(h->riff, "RIFF", 4);
  h->file_size_m8 = 36 + data_bytes;
  memcpy(h->wave, "WAVE", 4);
  memcpy(h->fmt, "fmt ", 4);
  h->fmt_size = 16;
  h->audio_fmt = 1; // PCM
  h->num_channels = channels;
  h->sample_rate = sample_rate;
  h->byte_rate = sample_rate * channels * (bits / 8);
  h->block_align = channels * (bits / 8);
  h->bits_per_sample = bits;
  memcpy(h->data_id, "data", 4);
  h->data_size = data_bytes;
}

static bool find_next_wav_path(char *out_path, size_t out_len) {
  struct stat st;
  for (int idx = 1; idx <= 999; idx++) {
    snprintf(out_path, out_len, "/sdcard/rec_%03d.wav", idx);
    if (stat(out_path, &st) != 0) {
      return true; // Unused filename found
    }
  }
  return false;
}

static void flush_silence() {
  static int16_t zeros[CHUNK_FRAMES * 2];
  memset(zeros, 0, sizeof(zeros));
  for (int i = 0; i < 3; i++) {
    esp_codec_dev_write(g_play_dev, zeros, sizeof(zeros));
  }
}

// ---------------- Record + Playback Implementation ----------------
static void do_record_and_playback() {
  static int16_t stereo_buf[CHUNK_FRAMES * 2];
  static int16_t mono_buf[CHUNK_FRAMES];

  char wav_path[64] = {0};
  FILE *fp = nullptr;
  bool use_sd = false;

  // Ensure speaker PA is OFF during recording
  set_pa_enable(false);
  xSemaphoreTake(g_i2c_mutex, portMAX_DELAY);
  esp_codec_dev_set_in_gain(g_rec_dev, g_mic_gain_db);
  xSemaphoreGive(g_i2c_mutex);
  delay(30);

  if (g_sd_mounted) {
    xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
    if (find_next_wav_path(wav_path, sizeof(wav_path))) {
      fp = fopen(wav_path, "wb");
      if (fp) {
        WavHeader hdr = {};
        fill_wav_header(&hdr, AUDIO_SAMPLE_RATE, 1, AUDIO_BITS, 0);
        fwrite(&hdr, 1, sizeof(hdr), fp);
        use_sd = true;
      }
    }
    xSemaphoreGive(g_spi_mutex);
  }

  if (!use_sd) {
    if (!g_ram_pcm) {
      g_ram_pcm_cap_samples = AUDIO_SAMPLE_RATE * 4; // 4 seconds fallback
      g_ram_pcm = (int16_t *)heap_caps_malloc(g_ram_pcm_cap_samples * sizeof(int16_t), MALLOC_CAP_8BIT);
    }
    g_ram_pcm_len_samples = 0;
    if (!g_ram_pcm) {
      Serial.println("[REC] ERROR: No SD card and RAM fallback alloc failed!");
      return;
    }
    Serial.println("[REC] WARNING: SD card not mounted; recording to RAM fallback (max 4s).");
  }

  g_state = AudioState::RECORDING;
  g_rec_stop_requested = false;
  g_stop_requested = false;

  char l1[32], l2[32];
  snprintf(l1, sizeof(l1), "GAIN:%.0fdB VOL:%d%%", g_mic_gain_db, g_spk_vol_pct);
  snprintf(l2, sizeof(l2), "%s", use_sd ? wav_path + 8 : "RAM FALLBACK (4S)");
  post_ui("RECORDING", l1, l2, "PRESS BOOT TO STOP", "PA: OFF");

  Serial.printf("\n[REC] START target=%s gain=%.1f dB (16kHz 16-bit 2-slot -> CH0 mono)\n",
                use_sd ? wav_path : "RAM", g_mic_gain_db);

  // Flush a couple stale DMA frames before recording
  for (int i = 0; i < 2; i++) {
    esp_codec_dev_read(g_rec_dev, stereo_buf, sizeof(stereo_buf));
  }

  uint32_t t_start = millis();
  uint32_t total_samples = 0;
  uint32_t clip_cnt = 0;
  int32_t  ch0_peak = 0;
  int32_t  ch1_peak = 0;
  double   ch0_sum_sq = 0.0;
  double   ch1_sum_sq = 0.0;
  const uint32_t max_rec_ms = use_sd ? 60000 : 4000;

  while (!g_rec_stop_requested && !g_stop_requested && (millis() - t_start) < max_rec_ms) {
    int ret = esp_codec_dev_read(g_rec_dev, stereo_buf, sizeof(stereo_buf));
    if (ret != ESP_CODEC_DEV_OK) {
      Serial.printf("[REC] esp_codec_dev_read err=%d\n", ret);
      break;
    }
    for (size_t i = 0; i < CHUNK_FRAMES; i++) {
      int16_t s0 = stereo_buf[2 * i];     // Valid MIC channel CH0
      int16_t s1 = stereo_buf[2 * i + 1]; // Silent channel CH1
      mono_buf[i] = s0;
      int32_t a0 = abs((int32_t)s0);
      int32_t a1 = abs((int32_t)s1);
      if (a0 > ch0_peak) ch0_peak = a0;
      if (a1 > ch1_peak) ch1_peak = a1;
      if (a0 >= 32760) clip_cnt++;
      ch0_sum_sq += (double)s0 * (double)s0;
      ch1_sum_sq += (double)s1 * (double)s1;
    }

    if (use_sd) {
      xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
      size_t nw = fwrite(mono_buf, sizeof(int16_t), CHUNK_FRAMES, fp);
      xSemaphoreGive(g_spi_mutex);
      total_samples += (uint32_t)nw;
      if (nw != CHUNK_FRAMES) {
        Serial.println("[REC] SD write short/error!");
        break;
      }
    } else {
      size_t can_copy = CHUNK_FRAMES;
      if (g_ram_pcm_len_samples + can_copy > g_ram_pcm_cap_samples) {
        can_copy = g_ram_pcm_cap_samples - g_ram_pcm_len_samples;
      }
      if (can_copy > 0) {
        memcpy(&g_ram_pcm[g_ram_pcm_len_samples], mono_buf, can_copy * sizeof(int16_t));
        g_ram_pcm_len_samples += can_copy;
        total_samples += (uint32_t)can_copy;
      }
      if (g_ram_pcm_len_samples >= g_ram_pcm_cap_samples) break;
    }
  }

  uint32_t dur_ms = millis() - t_start;
  uint32_t data_bytes = total_samples * sizeof(int16_t);
  double ch0_rms = (total_samples > 0) ? sqrt(ch0_sum_sq / (double)total_samples) : 0.0;
  double ch1_rms = (total_samples > 0) ? sqrt(ch1_sum_sq / (double)total_samples) : 0.0;
  double ch0_peak_dbfs = (ch0_peak > 0) ? 20.0 * log10((double)ch0_peak / 32768.0) : -99.9;
  double ch0_rms_dbfs  = (ch0_rms > 0.0) ? 20.0 * log10(ch0_rms / 32768.0) : -99.9;

  if (use_sd && fp) {
    xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
    WavHeader hdr = {};
    fill_wav_header(&hdr, AUDIO_SAMPLE_RATE, 1, AUDIO_BITS, data_bytes);
    fseek(fp, 0, SEEK_SET);
    fwrite(&hdr, 1, sizeof(hdr), fp);
    fflush(fp);
    fclose(fp);
    fp = nullptr;
    xSemaphoreGive(g_spi_mutex);
  }

  Serial.printf("[REC] DONE: file=%s duration=%lu ms samples=%lu bytes=%lu\n",
                use_sd ? wav_path : "RAM",
                (unsigned long)dur_ms, (unsigned long)total_samples, (unsigned long)data_bytes);
  Serial.printf("[REC] STATS: CH0_peak=%ld (%.1f dBFS) CH0_rms=%.1f (%.1f dBFS) clips=%lu | CH1_peak=%ld CH1_rms=%.1f\n",
                (long)ch0_peak, ch0_peak_dbfs, ch0_rms, ch0_rms_dbfs,
                (unsigned long)clip_cnt, (long)ch1_peak, ch1_rms);

  if (total_samples == 0 || g_stop_requested) {
    g_state = AudioState::IDLE;
    post_ui("IDLE", l1, "REC EMPTY/ABORTED", "READY", "");
    return;
  }

  // ---------------- Playback recorded audio ----------------
  g_state = AudioState::PLAYING_REC;
  g_stop_requested = false;
  char l3[32], l4[32];
  snprintf(l3, sizeof(l3), "DUR:%.1fS PK:%ld", (float)dur_ms / 1000.0f, (long)ch0_peak);
  snprintf(l4, sizeof(l4), "RMS:%.0f CLIP:%lu", ch0_rms, (unsigned long)clip_cnt);
  post_ui("PLAYING REC", l1, l2, l3, l4);

  xSemaphoreTake(g_i2c_mutex, portMAX_DELAY);
  esp_codec_dev_set_out_vol(g_play_dev, g_spk_vol_pct);
  xSemaphoreGive(g_i2c_mutex);
  set_pa_enable(true);
  delay(40);
  Serial.printf("[PLAY] START playback (%s, vol=%d%%, %lu bytes mono -> dual-slot stereo)\n",
                use_sd ? wav_path : "RAM", g_spk_vol_pct, (unsigned long)data_bytes);

  bool stopped_early = false;
  uint32_t played_samples = 0;

  if (use_sd) {
    xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
    fp = fopen(wav_path, "rb");
    if (fp) fseek(fp, sizeof(WavHeader), SEEK_SET);
    xSemaphoreGive(g_spi_mutex);

    while (fp && !g_stop_requested) {
      xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
      size_t nr = fread(mono_buf, sizeof(int16_t), CHUNK_FRAMES, fp);
      xSemaphoreGive(g_spi_mutex);
      if (nr == 0) break;
      for (size_t i = 0; i < nr; i++) {
        stereo_buf[2 * i]     = mono_buf[i];
        stereo_buf[2 * i + 1] = mono_buf[i];
      }
      esp_codec_dev_write(g_play_dev, stereo_buf, nr * 2 * sizeof(int16_t));
      played_samples += (uint32_t)nr;
    }
    if (g_stop_requested) stopped_early = true;
    if (fp) {
      xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
      fclose(fp);
      xSemaphoreGive(g_spi_mutex);
    }
  } else {
    size_t pos = 0;
    while (pos < g_ram_pcm_len_samples && !g_stop_requested) {
      size_t n = CHUNK_FRAMES;
      if (pos + n > g_ram_pcm_len_samples) n = g_ram_pcm_len_samples - pos;
      for (size_t i = 0; i < n; i++) {
        stereo_buf[2 * i]     = g_ram_pcm[pos + i];
        stereo_buf[2 * i + 1] = g_ram_pcm[pos + i];
      }
      esp_codec_dev_write(g_play_dev, stereo_buf, n * 2 * sizeof(int16_t));
      pos += n;
      played_samples += (uint32_t)n;
    }
    if (g_stop_requested) stopped_early = true;
  }

  flush_silence();
  set_pa_enable(false);
  g_state = AudioState::IDLE;

  Serial.printf("[PLAY] %s: played=%lu/%lu samples\n",
                stopped_early ? "STOPPED_BY_KEY" : "COMPLETED",
                (unsigned long)played_samples, (unsigned long)total_samples);
  post_ui(stopped_early ? "STOPPED" : "PLAY DONE", l1, l2, l3, l4);
}

// ---------------- 100Hz -> 7000Hz, 5.0s Logarithmic Sweep ----------------
static void do_log_sweep() {
  static int16_t stereo_buf[CHUNK_FRAMES * 2];

  const double f0 = 100.0;
  const double f1 = 7000.0;
  const double T  = 5.0;
  const double fs = (double)AUDIO_SAMPLE_RATE;
  const uint32_t total_samples = (uint32_t)(T * fs);
  const double k = f1 / f0;
  const double ln_k = log(k);
  const double amp = 0.80 * 32767.0;
  const uint32_t fade_samples = (uint32_t)(0.02 * fs); // 20 ms fade-in/out

  g_state = AudioState::PLAYING_SWEEP;
  g_stop_requested = false;

  char l1[32];
  snprintf(l1, sizeof(l1), "VOL:%d%% GAIN:%.0fdB", g_spk_vol_pct, g_mic_gain_db);
  post_ui("LOG SWEEP", l1, "100HZ -> 7000HZ", "DURATION: 5.0 SEC", "ANY KEY TO STOP");

  xSemaphoreTake(g_i2c_mutex, portMAX_DELAY);
  esp_codec_dev_set_out_vol(g_play_dev, g_spk_vol_pct);
  xSemaphoreGive(g_i2c_mutex);
  set_pa_enable(true);
  delay(40);
  Serial.printf("\n[SWEEP] START 100Hz -> 7000Hz log sweep, 5.0s, vol=%d%%\n", g_spk_vol_pct);

  uint32_t n = 0;
  bool stopped_early = false;
  while (n < total_samples && !g_stop_requested) {
    size_t chunk = CHUNK_FRAMES;
    if (n + chunk > total_samples) chunk = total_samples - n;
    for (size_t i = 0; i < chunk; i++) {
      uint32_t idx = n + (uint32_t)i;
      double t = (double)idx / fs;
      double phase = 2.0 * M_PI * f0 * (T / ln_k) * (pow(k, t / T) - 1.0);
      double env = 1.0;
      if (idx < fade_samples) {
        env = 0.5 * (1.0 - cos(M_PI * (double)idx / (double)fade_samples));
      } else if (idx > (total_samples - fade_samples)) {
        uint32_t rem = total_samples - idx;
        env = 0.5 * (1.0 - cos(M_PI * (double)rem / (double)fade_samples));
      }
      int16_t s = (int16_t)(amp * env * sin(phase));
      stereo_buf[2 * i]     = s;
      stereo_buf[2 * i + 1] = s;
    }
    esp_codec_dev_write(g_play_dev, stereo_buf, chunk * 2 * sizeof(int16_t));
    n += (uint32_t)chunk;
  }
  if (g_stop_requested) stopped_early = true;

  flush_silence();
  set_pa_enable(false);
  g_state = AudioState::IDLE;

  Serial.printf("[SWEEP] %s (played %.2f / 5.00 s)\n",
                stopped_early ? "STOPPED_BY_KEY" : "COMPLETED",
                (double)n / fs);
  post_ui(stopped_early ? "SWEEP STOP" : "SWEEP DONE", l1, "100HZ -> 7000HZ", "READY", "");
}

// ---------------- Audio Task ----------------
static void AudioTask(void *arg) {
  AudioCmd cmd;
  while (true) {
    if (xQueueReceive(g_audio_cmd_q, &cmd, portMAX_DELAY) == pdTRUE) {
      if (cmd == AudioCmd::BOOT_CLICK) {
        if (g_state == AudioState::IDLE) {
          do_record_and_playback();
        }
      } else if (cmd == AudioCmd::PWR_CLICK) {
        if (g_state == AudioState::IDLE) {
          do_log_sweep();
        }
      }
    }
  }
}

// ---------------- Button Dispatch & Task ----------------
static void handle_boot_click(const char *src) {
  AudioState st = g_state;
  Serial.printf("[INPUT] BOOT_CLICK (%s) while state=%d\n", src, (int)st);
  if (st == AudioState::RECORDING) {
    g_rec_stop_requested = true;
  } else if (st == AudioState::PLAYING_REC || st == AudioState::PLAYING_SWEEP) {
    g_stop_requested = true;
  } else {
    AudioCmd c = AudioCmd::BOOT_CLICK;
    xQueueSend(g_audio_cmd_q, &c, 0);
  }
}

static void handle_pwr_click(const char *src) {
  AudioState st = g_state;
  Serial.printf("[INPUT] PWR_CLICK (%s) while state=%d\n", src, (int)st);
  if (st == AudioState::PLAYING_REC || st == AudioState::PLAYING_SWEEP) {
    g_stop_requested = true;
  } else if (st == AudioState::RECORDING) {
    // Keep PWR harmless or ignore during recording; BOOT stops recording
    Serial.println("[INPUT] PWR ignored during recording (press BOOT to stop & play).");
  } else {
    AudioCmd c = AudioCmd::PWR_CLICK;
    xQueueSend(g_audio_cmd_q, &c, 0);
  }
}

static void ButtonTask(void *arg) {
  while (true) {
    g_boot_btn.tick();
    g_pwr_btn.tick();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---------------- Hardware Initialization ----------------
static void init_i2c_and_tca9554() {
  g_i2c_mutex = xSemaphoreCreateMutex();
  g_spi_mutex = xSemaphoreCreateMutex();

  i2c_master_bus_config_t bus_cfg = {};
  bus_cfg.i2c_port = I2C_NUM_0;
  bus_cfg.sda_io_num = PIN_I2C_SDA;
  bus_cfg.scl_io_num = PIN_I2C_SCL;
  bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
  bus_cfg.glitch_ignore_cnt = 7;
  bus_cfg.flags.enable_internal_pullup = true;
  ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &g_i2c_bus));

  i2c_device_config_t dcfg = {};
  dcfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  dcfg.device_address = ADDR_TCA9554;
  dcfg.scl_speed_hz = 100000;
  ESP_ERROR_CHECK(i2c_master_bus_add_device(g_i2c_bus, &dcfg, &g_dev_tca));

  // Read-modify-write TCA9554: EXIO0=1(EPD), EXIO1=1(Audio), EXIO3=0(PA off), EXIO5=1(PWR hold)
  uint8_t reg_out = 0x01, reg_cfg = 0x03;
  uint8_t cur_out = 0, cur_cfg = 0xFF;
  i2c_master_transmit_receive(g_dev_tca, &reg_out, 1, &cur_out, 1, 1000);
  i2c_master_transmit_receive(g_dev_tca, &reg_cfg, 1, &cur_cfg, 1, 1000);

  const uint8_t mask = (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5);
  uint8_t new_out = (cur_out & (uint8_t)(~mask)) | (1 << 0) | (1 << 1) | (1 << 5);
  uint8_t new_cfg = cur_cfg & (uint8_t)(~mask);

  uint8_t w1[2] = {0x01, new_out};
  uint8_t w2[2] = {0x03, new_cfg};
  ESP_ERROR_CHECK(i2c_master_transmit(g_dev_tca, w1, 2, 1000));
  ESP_ERROR_CHECK(i2c_master_transmit(g_dev_tca, w2, 2, 1000));
  Serial.printf("[TCA9554] RMW OK: OUT 0x%02X->0x%02X, CFG 0x%02X->0x%02X\n",
                cur_out, new_out, cur_cfg, new_cfg);
  delay(80);
}

static void init_spi_sd_and_epd() {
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
  gpio_config(&busy_cfg);

  spi_bus_config_t bus_cfg = {};
  bus_cfg.miso_io_num = PIN_SPI_MISO;
  bus_cfg.mosi_io_num = PIN_SPI_MOSI;
  bus_cfg.sclk_io_num = PIN_SPI_SCK;
  bus_cfg.quadwp_io_num = -1;
  bus_cfg.quadhd_io_num = -1;
  bus_cfg.max_transfer_sz = 40000;
  ESP_ERROR_CHECK(spi_bus_initialize(SHARED_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

  // Mount TF card BEFORE EPD commands (with retries, never auto-format)
  esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {};
  mount_cfg.format_if_mount_failed = false;
  mount_cfg.max_files = 5;
  mount_cfg.allocation_unit_size = 512;

  const int freqs[3] = {10000, 4000, 1000};
  for (int i = 0; i < 3; i++) {
    gpio_set_level(PIN_EPD_CS, 1);
    gpio_set_level(PIN_SD_CS, 1);
    delay(40);
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SHARED_SPI_HOST;
    host.max_freq_khz = freqs[i];
    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = PIN_SD_CS;
    slot_cfg.host_id = SHARED_SPI_HOST;
    esp_err_t err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot_cfg, &mount_cfg, &g_sd_card);
    if (err == ESP_OK && g_sd_card != nullptr) {
      g_sd_mounted = true;
      double gb = ((double)g_sd_card->csd.capacity * g_sd_card->csd.sector_size) / (1024.0 * 1024.0 * 1024.0);
      Serial.printf("[SD] Mounted /sdcard OK (attempt %d, %.2f GB)\n", i + 1, gb);
      break;
    }
    Serial.printf("[SD] Mount attempt %d failed: %s\n", i + 1, esp_err_to_name(err));
    delay(200);
  }

  epd_init_full_and_partial();
  Serial.printf("[EPD] Init %s\n", g_epd_ready ? "OK" : "FAILED");
}

static void init_audio_codec() {
  set_codec_board_type("C6_ePaper_1_54");
  codec_init_cfg_t cfg = {};
  cfg.in_mode = CODEC_I2S_MODE_STD;
  cfg.out_mode = CODEC_I2S_MODE_STD;
  cfg.in_use_tdm = false;
  cfg.reuse_dev = false;
  int r = init_codec(&cfg);
  Serial.printf("[CODEC] init_codec(C6_ePaper_1_54, STD) => %d\n", r);
  g_play_dev = get_playback_handle();
  g_rec_dev  = get_record_handle();
  assert(g_play_dev && g_rec_dev);

  esp_codec_dev_sample_info_t fs = {};
  fs.sample_rate = AUDIO_SAMPLE_RATE;
  fs.channel = 2; // 2 I2S slots (CH0=valid MIC, CH1=0)
  fs.bits_per_sample = AUDIO_BITS;
  ESP_ERROR_CHECK(esp_codec_dev_open(g_play_dev, &fs));
  ESP_ERROR_CHECK(esp_codec_dev_open(g_rec_dev, &fs));
  ESP_ERROR_CHECK(esp_codec_dev_set_out_vol(g_play_dev, g_spk_vol_pct));
  ESP_ERROR_CHECK(esp_codec_dev_set_in_gain(g_rec_dev, g_mic_gain_db));
  Serial.printf("[CODEC] ES8311 opened: 16kHz 16-bit 2-slot | MIC gain=%.1f dB | SPK vol=%d%%\n",
                g_mic_gain_db, g_spk_vol_pct);
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && (millis() - t0) < 3000) delay(10);
  delay(200);

  Serial.println("\n========================================================");
  Serial.println("[AUDIO] ESP32-C6-ePaper-1.54 Interactive MIC/SPK Test");
  Serial.println("========================================================");

  init_i2c_and_tca9554();
  init_spi_sd_and_epd();
  init_audio_codec();

  g_audio_cmd_q = xQueueCreate(4, sizeof(AudioCmd));
  g_ui_q = xQueueCreate(1, sizeof(UiStatus));

  g_boot_btn.setup(PIN_BOOT_BTN, INPUT_PULLUP, true);
  g_pwr_btn.setup(PIN_PWR_BTN, INPUT_PULLUP, true);
  g_boot_btn.setDebounceMs(30);
  g_pwr_btn.setDebounceMs(30);
  g_boot_btn.setClickMs(250);
  g_pwr_btn.setClickMs(250);
  g_boot_btn.attachClick([]() { handle_boot_click("GPIO9"); });
  g_pwr_btn.attachClick([]() { handle_pwr_click("GPIO2"); });

  xTaskCreate(DisplayTask, "DisplayTask", 4096, nullptr, 2, nullptr);
  xTaskCreate(AudioTask,   "AudioTask",   8192, nullptr, 4, nullptr);
  xTaskCreate(ButtonTask,  "ButtonTask",  3072, nullptr, 5, nullptr);

  char l1[32], l2[32];
  snprintf(l1, sizeof(l1), "GAIN:%.0fdB VOL:%d%%", g_mic_gain_db, g_spk_vol_pct);
  snprintf(l2, sizeof(l2), "SD:%s PA:OFF", g_sd_mounted ? "MOUNTED" : "NONE(RAM)");
  post_ui("READY", l1, l2, "BOOT: REC->PLAY", "PWR : 5S SWEEP");

  Serial.println("[AUDIO] Controls:");
  Serial.println("  BOOT single-click : Start recording -> second click stops & plays back");
  Serial.println("  PWR  single-click : Play 100Hz->7000Hz 5s log sweep");
  Serial.println("  Any key           : Stop active playback/sweep");
  Serial.println("  Serial cmds       : r (BOOT), w (PWR sweep), x (stop), g <dB>, v <0-100>");
  Serial.println("[AUDIO] READY");
}

void loop() {
  // Handle optional serial commands for gain/volume tuning or remote test trigger
  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (line == "r") {
      handle_boot_click("SERIAL");
    } else if (line == "w") {
      handle_pwr_click("SERIAL");
    } else if (line == "x") {
      g_stop_requested = true;
      g_rec_stop_requested = true;
      Serial.println("[SERIAL] Stop requested.");
    } else if (line.startsWith("g ")) {
      float ng = line.substring(2).toFloat();
      if (ng >= 0.0f && ng <= 48.0f) {
        g_mic_gain_db = ng;
        xSemaphoreTake(g_i2c_mutex, portMAX_DELAY);
        esp_codec_dev_set_in_gain(g_rec_dev, g_mic_gain_db);
        xSemaphoreGive(g_i2c_mutex);
        Serial.printf("[SERIAL] MIC gain set to %.1f dB\n", g_mic_gain_db);
      }
    } else if (line.startsWith("v ")) {
      int nv = line.substring(2).toInt();
      if (nv >= 0 && nv <= 100) {
        g_spk_vol_pct = nv;
        xSemaphoreTake(g_i2c_mutex, portMAX_DELAY);
        esp_codec_dev_set_out_vol(g_play_dev, g_spk_vol_pct);
        xSemaphoreGive(g_i2c_mutex);
        Serial.printf("[SERIAL] SPK volume set to %d%%\n", g_spk_vol_pct);
      }
    }
  }
  delay(20);
}
