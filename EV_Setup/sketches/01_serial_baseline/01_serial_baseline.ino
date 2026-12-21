#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_system.h>

static uint32_t hb_seq = 0;
static uint32_t last_hb_ms = 0;

static const char *flashModeStr(FlashMode_t m) {
  switch (m) {
    case FM_QIO:  return "QIO";
    case FM_QOUT: return "QOUT";
    case FM_DIO:  return "DIO";
    case FM_DOUT: return "DOUT";
    case FM_FAST_READ: return "FAST_READ";
    case FM_SLOW_READ: return "SLOW_READ";
    default: return "UNKNOWN";
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && (millis() - t0) < 3000) {
    delay(10);
  }
  delay(200);

  esp_chip_info_t chip_info;
  esp_chip_info(&chip_info);
  uint32_t flash_size = 0;
  esp_flash_get_size(NULL, &flash_size);
  uint64_t mac = ESP.getEfuseMac();

  Serial.println("================================================");
  Serial.println("[BASELINE] ESP32-C6-ePaper-1.54 Serial Baseline");
  Serial.println("================================================");
  Serial.printf("Chip Model      : %s\n", ESP.getChipModel());
  Serial.printf("Chip Revision   : v%d.%d (raw=%d)\n",
                chip_info.revision / 100, chip_info.revision % 100, chip_info.revision);
  Serial.printf("CPU Cores       : %d\n", chip_info.cores);
  Serial.printf("CPU Frequency   : %lu MHz\n", (unsigned long)ESP.getCpuFreqMHz());
  Serial.printf("Flash Size      : %lu bytes (%.2f MB)\n",
                (unsigned long)flash_size, (double)flash_size / (1024.0 * 1024.0));
  Serial.printf("Flash Mode/Freq : %s @ %lu MHz\n",
                flashModeStr(ESP.getFlashChipMode()),
                (unsigned long)(ESP.getFlashChipSpeed() / 1000000UL));
  Serial.printf("Arduino/IDF SDK : %s\n", ESP.getSdkVersion());
  Serial.printf("eFuse MAC       : %02X:%02X:%02X:%02X:%02X:%02X\n",
                (uint8_t)(mac & 0xFF), (uint8_t)((mac >> 8) & 0xFF),
                (uint8_t)((mac >> 16) & 0xFF), (uint8_t)((mac >> 24) & 0xFF),
                (uint8_t)((mac >> 32) & 0xFF), (uint8_t)((mac >> 40) & 0xFF));
  Serial.printf("Free Heap       : %lu bytes\n", (unsigned long)ESP.getFreeHeap());
  Serial.printf("Sketch Size     : %lu / %lu bytes\n",
                (unsigned long)ESP.getSketchSize(),
                (unsigned long)(ESP.getSketchSize() + ESP.getFreeSketchSpace()));
  Serial.println("[BASELINE] BOOT_OK");
  last_hb_ms = millis();
}

void loop() {
  uint32_t now = millis();
  if (now - last_hb_ms >= 1000) {
    last_hb_ms = now;
    hb_seq++;
    Serial.printf("[HB] seq=%lu uptime_ms=%lu free_heap=%lu min_free_heap=%lu\n",
                  (unsigned long)hb_seq,
                  (unsigned long)now,
                  (unsigned long)ESP.getFreeHeap(),
                  (unsigned long)ESP.getMinFreeHeap());
  }
  delay(10);
}
