#pragma once
#include <stdint.h>

enum class AudioState : int {
  IDLE = 0,
  RECORDING,
  PLAYING_REC,
  PLAYING_SWEEP
};

enum class AudioCmd : int {
  NONE = 0,
  BOOT_CLICK,
  PWR_CLICK,
  STOP_ALL
};

struct UiStatus {
  char title[24];
  char line1[32];
  char line2[32];
  char line3[32];
  char line4[32];
};

struct __attribute__((packed)) WavHeader {
  char     riff[4];
  uint32_t file_size_m8;
  char     wave[4];
  char     fmt[4];
  uint32_t fmt_size;
  uint16_t audio_fmt;
  uint16_t num_channels;
  uint32_t sample_rate;
  uint32_t byte_rate;
  uint16_t block_align;
  uint16_t bits_per_sample;
  char     data_id[4];
  uint32_t data_size;
};
