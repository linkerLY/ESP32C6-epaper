# Waveshare ESP32-C6-ePaper-1.54 环境搭建与硬件测试报告

- **测试日期**：2026-12-21
- **工作目录**：`D:\Projects\ESP32C6-epaper\EV_Setup`
- **宿主机系统**：Microsoft Windows 10 专业版 64 位（10.0.19045）
- **串口与连接**：`COM6`（原生 USB-Serial/JTAG，`USB\VID_303A&PID_1001`，未额外安装 USB 转串口驱动）
- **外设连接情况**：
  - **TF 卡**：已插入，实测 **32GB（29.81 GiB / 32,010,928,128 字节）**，卡上原有全部 6 项文件/目录均完好保留
  - **扬声器**：用户确认已连接并已自行测试（按用户要求跳过本轮交互听音环节）
  - **按键（BOOT/PWR）**：用户确认已正常连接并已自行测试（按用户要求跳过本轮交互按键环节）
  - **电池**：未确认是否物理接入锂电池（ADC 读数 `4.066 V` 不作为已接电池或充电正常的依据）

---

## 一、工具链与芯片实测摘要

| 项目 | 实测结果 | 证据日志 |
|---|---|---|
| Arduino CLI | `1.5.1`（Commit `01f3d4f2b`，官方 SHA256 `fabe42e0eb04d00e776a66178299ff95a46c623dbc260f997e58fd514853dd40` 校验通过） | `logs/01_core_install.log` |
| ESP32 Core | `esp32:esp32@3.3.0`（IDF `v5.5-1-gb66b5448e0`，内含 `esptool v5.0.0`） | `logs/01_core_install.log` |
| 官方仓库 | `waveshareteam/ESP32-C6-ePaper-1.54`，检出 `c4c47b6a8001f9daa50b38912393c158371e03be` | `vendor/ESP32-C6-ePaper-1.54` |
| 配套库 | `lvgl 9.3.0`（含微雪 `lv_conf.h`，未混装 LVGL 8）、`OneButton 2.6.2` | `logs/01_core_install.log` |
| 芯片型号与版本 | `ESP32-C6 (QFN40) (revision v0.2)`，160MHz，40MHz 晶振，Single Core + LP Core | `logs/chip_and_flash_info_20261221_134542.log` |
| BASE MAC | `20:6e:f1:16:a2:40`（扩展 `20:6e:f1:ff:fe:16:a2:40`） | `logs/chip_and_flash_info_20261221_134542.log` |
| Flash 芯片 | Manufacturer `0x20`，Device `0x4018`，**16MB** | `logs/chip_and_flash_info_20261221_134542.log` |
| 原厂全量备份 | `backups/factory_flash_16MB_20261221_134542.bin`（`16777216` 字节，SHA256 `733d11145e3adc16d87796c07c47dfdf990dab5dbcdf0b3b4478ae9bfeaa6ac4`） | `logs/flash_backup_20261221_134542.log` |
| FQBN | `esp32:esp32:esp32c6:CDCOnBoot=cdc,CPUFreq=160,FlashFreq=80,FlashMode=qio,FlashSize=16M,PartitionScheme=huge_app,UploadSpeed=921600` | `scripts/env.ps1` |

---

## 二、分层硬件验证结果

### 1. 已执行并通过（设备实测与串口日志验证）

| 验证项 | 实测详情 | 原始日志 |
|---|---|---|
| 基础串口编译/烧录/心跳（`01_serial_baseline`） | 编译通过（Flash 8% / RAM 4%），921600 烧录校验通过；串口采集到完整启动信息及 1Hz 心跳（`seq=1..7`，Free Heap `435652 B`） | `logs/02_build_baseline.log`, `logs/04_upload_baseline.log`, `logs/05_serial_baseline.log` |
| 64KB RAM 分配读写校验 | `heap_caps_malloc(65536)` 正码与反码两轮逐字节校验 0 错误，释放后堆完全恢复（`341096 -> 275544 -> 341096 B`） | `logs/07_serial_hw_diagnostics.log` |
| 共享 I2C 总线（GPIO18/8） | 使用 ESP-IDF `driver/i2c_master.h` 统一初始化，扫描到全部 4 个板载器件：`0x18`、`0x20`、`0x51`、`0x70` | `logs/07_serial_hw_diagnostics.log` |
| TCA9554（`0x20`）读改写与读回 | 读改写保留无关位，设置 `OUT=0x23`、`CFG=0xC4`（`EXIO0_EPD=1`, `EXIO1_AUD=1`, `EXIO3_PA=0`, `EXIO4_LED=0`, `EXIO5_HOLD=1`），读回寄存器完全一致 | `logs/07_serial_hw_diagnostics.log` |
| ES8311（`0x18`）I2C 通信与编解码初始化 | 诊断程序读回 ID `0xFD=0x83, 0xFE=0x11, 0xFF=0x01`；`03_mic_spk_test` 复用共享 `I2C_NUM_0` 总线成功打开 ES8311（`16kHz / 16-bit / 2-slot`，MIC 增益 `35.0 dB`，扬声器音量 `70%`） | `logs/07_serial_hw_diagnostics.log`, `logs/10_serial_mic_spk_boot.log` |
| PCF85063 RTC（`0x51`）I2C 与当前走时 | 非破坏性只读：I2C 通信正常，`STOP=0`；间隔 2.5s 秒计数由 `08:05:56` 正常递增至 `08:05:59`（`delta_sec=3`）。*注：OS 标志与日历见第 3 节* | `logs/07_serial_hw_diagnostics.log` |
| SHTC3（`0x70`）温湿度读取与 CRC 校验 | 唤醒成功，ID `0x0887`（CRC `0x5B` OK，掩码 `0x0807` 匹配）；温度 `0x699D`（CRC OK）、湿度 `0x2849`（CRC OK）；原始公式 `27.20 °C`（微雪 `-6°C` 补偿 `21.20 °C`），湿度 `15.74 %RH` | `logs/07_serial_hw_diagnostics.log` |
| Wi-Fi 扫描 | STA 模式扫描发现 **21 个**周边热点（最强 `HWL_01` `-32 dBm`），未连接未知网络 | `logs/07_serial_hw_diagnostics.log` |
| BLE 扫描 | 3 秒主动扫描发现 **106 个** BLE 广播设备；按 3.3.0 已知限制仅停止扫描并清理结果，未调用 `BLEDevice::deinit(true)` | `logs/07_serial_hw_diagnostics.log` |
| TF 卡挂载、容量、扇区读取与目录枚举 | 共享 SPI 优先于墨水屏初始化，`format_if_mount_failed=false`，第 1 次尝试（10MHz）即挂载成功；容量 **29.81 GiB（32,010,928,128 B，62,521,344 × 512B）**；Sector 0 读取有效签名 `0x55 0xAA`；根目录枚举 6 项现有文件/目录未改动（`time_lapse`, `record`, `log`, `abnormal_log`, `sdcard.txt`, `mic-spk-tests`） | `logs/07_serial_hw_diagnostics.log`, `logs/10_serial_mic_spk_boot.log` |
| 墨水屏 1.54" 200×200 握手与超时保护 | 确认 `EXIO0=1` 后初始化 SPI 面板，BUSY 等待带超时保护（`hw_rst=0ms, sw_rst=5ms, wf=9ms, lut=0ms, refresh=1775ms`），无超时 | `logs/07_serial_hw_diagnostics.log` |
| 独立 MIC/SPK 交互固件编译/烧录/启动（`03_mic_spk_test`） | 编译通过（Flash 14% / RAM 8%）、烧录校验通过；启动日志确认 TCA9554 RMW OK、TF 卡挂载成功（29.81 GB）、EPD Init OK、共享 I2C ES8311 打开（`16kHz 16-bit 2-slot | MIC gain=35.0 dB | SPK vol=70%`）及 `[AUDIO] READY` | `logs/08_build_mic_spk_test.log`, `logs/09_upload_mic_spk_test.log`, `logs/10_serial_mic_spk_boot.log` |

---

### 2. 实物观察确认

| 验证项 | 确认结果 | 说明 |
|---|---|---|
| 墨水屏 200×200 显示效果 | **用户目视确认通过** | `02_hw_diagnostics` 刷新黑色外边框、标题栏 `ESP32-C6 EPD 1.54`、诊断参数摘要及 `16×16` 黑白棋盘格后，用户回复确认“屏幕显示正常”。 |

---

### 3. 失败或异常（含已知软件限制与状态记录）

本轮测试**无硬件故障项**，但如实记录以下 2 项状态/软件限制：

1. **PCF85063 RTC `OS=1` 状态与未校准日历**：
   - 读得寄存器 `SEC_RAW=0xD6`（bit7 `OS=1`），原始日历时间为 `2000-03-04 (w6) 08:05:56`。
   - 结论区分：**当前正在走时（已验证通过）**；**日历时间不准确（未校时）**；**断电保持能力尚未验证**。遵循测试规范，未擅自清除 `OS` 标志或覆写原时间。
2. **Arduino-ESP32 3.3.0 `BLEDevice::deinit(true)` 已知软件限制**：
   - 本平台 Arduino-ESP32 3.3.0 调用 `BLEDevice::deinit(true)` 可能在控制器释放路径触发堆错误。诊断固件已按规范改为停止扫描、清理结果并保持 BLE 控制器初始化，实测稳定通过，不判定为硬件损坏。

---

### 4. 因未连接外设或用户要求而跳过

| 验证项 | 跳过原因 | 说明 |
|---|---|---|
| BOOT / PWR 实际按键事件采集 | **用户明确要求跳过** | 初始电平已读取（`BOOT=1, PWR=1`）；用户确认按键已正常连接且已自行测试过，要求跳过本轮交互按键采集。 |
| 独立 MIC 录音回放与 100Hz→7000Hz 5 秒对数扫频实听 | **用户明确要求跳过** | 固件 `03_mic_spk_test` 已烧录就绪（支持 TF 卡新文件名 WAV 录音、CH0 单声道提取、统计打印、功放按需开关及 5 秒对数扫频）；用户确认扬声器已连接并自行测试过，要求跳过本轮实听环节，因此**未记录本轮实时录音统计及主观听感结论**。 |

---

### 5. 尚未验证

| 验证项 | 当前状态与说明 |
|---|---|
| 电池供电、电压准确度与充放电测试 | `GPIO0` ADC 实测 `raw_avg=2042`、`pin_mv=2033 mV`、换算 `VBAT_est=4.066 V`。因未确认是否物理接入锂电池，且仅 USB 供电时该引脚亦可测得约 `4.1V`，故不作为电池电压或充电正常的有效证据。 |
| RTC 校时与断电保持测试 | 仅执行了非破坏性走时读取；未执行校时后断电再上电验证 `OS=0` 保持能力。 |
| `03_mic_spk_test` 实时录音采样指标与主观听感 | 因用户要求跳过，MIC 实采 `CH0` 峰值/RMS/削波计数及 35dB 增益 / 70% 音量的主观听感尚未在本轮留下实测记录。后续随时可按 `BOOT`（单击录音/再次单击停止回放）或 `PWR`（单击播放 5 秒 100Hz→7000Hz 对数扫频）配合 `scripts/monitor.ps1` 直接验证。 |

---

## 三、交付文件索引

- 环境与恢复说明：[README.md](file:///d:/Projects/ESP32C6-epaper/EV_Setup/README.md)
- 工具链配置：[arduino-cli.yaml](file:///d:/Projects/ESP32C6-epaper/EV_Setup/arduino/arduino-cli.yaml)
- 脚本目录：`EV_Setup/scripts/`（`env.ps1`, `build.ps1`, `upload.ps1`, `monitor.ps1`, `backup_flash.ps1`, `restore_flash.ps1`）
- 固件源码：`EV_Setup/sketches/`（`01_serial_baseline`, `02_hw_diagnostics`, `03_mic_spk_test`）
- 原厂 Flash 备份：`EV_Setup/backups/factory_flash_16MB_20261221_134542.bin`（及 `.sha256`）
- 原始日志：`EV_Setup/logs/`（共 12 份安装、芯片信息、备份、编译、烧录与串口日志）
