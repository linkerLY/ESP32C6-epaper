# ESP32-C6-ePaper-1.54 开发与测试环境（`EV_Setup`）

本目录为微雪 **Waveshare ESP32-C6-ePaper-1.54** 的独立项目内开发环境、备份、测试固件、脚本与实测日志汇总，不依赖全局 `PATH` 或全局 Arduino 配置。

## 1. 环境与版本记录

| 项目 | 实测 / 安装值 |
|---|---|
| 工作目录 | `D:\Projects\ESP32C6-epaper\EV_Setup` |
| 操作系统 | Microsoft Windows 10 专业版 64 位（10.0.19045） |
| 代理设置 | 自动读取 Windows 系统代理（当前实测 `http://127.0.0.1:7897`），通过 `ARDUINO_NETWORK_PROXY` 传给 Arduino CLI |
| 识别串口 | `COM6`（原生 USB-Serial/JTAG，`USB\VID_303A&PID_1001`） |
| 实测芯片 | `ESP32-C6 (QFN40) (revision v0.2)`，单核 + LP Core，160MHz，40MHz 晶振 |
| 实测 MAC | BASE MAC `20:6e:f1:16:a2:40`（扩展 `20:6e:f1:ff:fe:16:a2:40`） |
| 实测 Flash | Manufacturer `0x20`，Device `0x4018`，**16MB** |
| Arduino CLI | `1.5.1`（Commit `01f3d4f2b`，官方 SHA256 `fabe42e0eb04d00e776a66178299ff95a46c623dbc260f997e58fd514853dd40` 校验通过） |
| ESP32 Core | `esp32:esp32@3.3.0`（IDF `v5.5-1-gb66b5448e0`，内含 `esptool v5.0.0`） |
| 官方仓库 | `https://github.com/waveshareteam/ESP32-C6-ePaper-1.54`，检出提交 `c4c47b6a8001f9daa50b38912393c158371e03be` |
| 配套库 | `lvgl` **9.3.0**（含微雪 `lv_conf.h`，未混装 LVGL 8）、`OneButton` **2.6.2** |

## 2. 开发板与 FQBN 配置

```text
esp32:esp32:esp32c6:CDCOnBoot=cdc,CPUFreq=160,FlashFreq=80,FlashMode=qio,FlashSize=16M,PartitionScheme=huge_app,UploadSpeed=921600
```

- **Board**：ESP32C6 Dev Module
- **USB CDC On Boot**：Enabled (`cdc`)
- **CPU / Flash**：160MHz / 16MB / QIO / 80MHz
- **Partition**：Huge APP（3MB APP / 1MB SPIFFS，无 OTA；遵循微雪示例，未使用全部 16MB 空间）
- **Upload Speed**：921600（如不稳定可在脚本中传 `-UploadSpeed 115200`）
- **Serial Monitor**：115200

## 3. 目录结构

- `tools/arduino-cli/`：项目内独立 Arduino CLI 1.5.1（Git 忽略，按下方地址下载）
- `arduino/`：
  - `arduino-cli.yaml.template`：可移植配置模板（纳入 Git）
  - `arduino-cli.yaml`：按本机绝对路径生成的配置（Git 忽略）
  - `data/`、`downloads/`、`user/libraries/`：工具链与配套库（Git 忽略，由 `setup_env.ps1` 拉取）
- `vendor/ESP32-C6-ePaper-1.54/`：微雪官方仓库（提交 `c4c47b6`，Git 忽略，避免嵌套仓库）
- `backups/`：烧录前全量 16MB 原厂 Flash 备份（`*.bin` 体积较大，Git 忽略仅保留在原机本地；`*.sha256` 校验文件纳入 Git）
- `sketches/`：
  - `01_serial_baseline/`：基础串口启动信息与 1Hz 心跳固件
  - `02_hw_diagnostics/`：综合硬件诊断固件（RAM/I2C/TCA9554/ES8311/RTC/SHTC3/Wi-Fi/BLE/TF卡/墨水屏/ADC/按键）
  - `03_mic_spk_test/`：独立 MIC/SPK 录音回放与 100Hz→7000Hz 5 秒对数扫频交互固件
- `scripts/`：可重复执行的 PowerShell 工具脚本（含 `setup_env.ps1` 一键重建脚本）
- `logs/`：原始安装、芯片读取、备份、编译、烧录与串口日志

## 4. 安装包与依赖下载地址（其他终端复现环境）

为保持 Git 仓库轻量，安装包、下载缓存、编译产物、官方仓库副本与 `16MB` 原始 Flash 镜像均不提交至 Git。在新终端克隆本仓库后，请按以下官方地址下载还原。

| 组件 | 已验证版本 / 提交 | 官方下载地址 | 校验 / 备注 |
|---|---|---|---|
| Arduino CLI (Windows x64) | `v1.5.1` | https://github.com/arduino/arduino-cli/releases/download/v1.5.1/arduino-cli_1.5.1_Windows_64bit.zip | SHA256：`fabe42e0eb04d00e776a66178299ff95a46c623dbc260f997e58fd514853dd40` |
| Arduino CLI 校验文件 | `v1.5.1` | https://github.com/arduino/arduino-cli/releases/download/v1.5.1/1.5.1-checksums.txt | 含各平台包官方校验和 |
| Arduino CLI 发布页 (Linux/macOS) | `v1.5.1` | https://github.com/arduino/arduino-cli/releases/tag/v1.5.1 | 非 Windows 终端从此页获取对应平台包 |
| ESP32 Arduino Core 索引 | `3.3.0` | https://espressif.github.io/arduino-esp32/package_esp32_index.json | 由 `arduino-cli` 自动读取并下载编译工具链 |
| ESP32 Arduino Core 发布页 | `3.3.0` | https://github.com/espressif/arduino-esp32/releases/tag/3.3.0 | 含 `esp32:esp32@3.3.0` 对应 IDF `v5.5` 说明 |
| 微雪官方仓库（含配套库与示例） | `c4c47b6a8001f9daa50b38912393c158371e03be` | https://github.com/waveshareteam/ESP32-C6-ePaper-1.54 | 内含 `LVGL 9.3.0`（+ `lv_conf.h`）、`OneButton 2.6.2`、`02_Example/`、`04_Schematic/` |

### 方式一：Windows 一键复现（推荐）
```powershell
powershell -ExecutionPolicy Bypass -File .\EV_Setup\scripts\setup_env.ps1
```
如需显式指定代理地址，可追加 `-ProxyUrl "http://127.0.0.1:7897"`。脚本会自动：
1. 由 `arduino/arduino-cli.yaml.template` 生成当前机器路径的 `arduino/arduino-cli.yaml`；
2. 下载并校验 Arduino CLI `1.5.1`；
3. 顺序执行 `core update-index` 与 `core install esp32:esp32@3.3.0`（避免并发写缓存）；
4. 克隆官方仓库并检出 `c4c47b6a8001f9daa50b38912393c158371e03be`，仅拷贝 `lvgl9`（`9.3.0` + `lv_conf.h`）与 `OneButton 2.6.2`（不同时安装 `lvgl8`）。

### 方式二：手动复现
1. 下载上方 Arduino CLI `1.5.1` 并解压至 `EV_Setup\tools\arduino-cli\`，校验 SHA256；
2. 复制 `EV_Setup\arduino\arduino-cli.yaml.template` 为 `arduino-cli.yaml`，并将 `<EV_SETUP_DIR>` 替换为当前机器 `EV_Setup` 的实际绝对路径；
3. 若走代理，在 PowerShell 中先执行：
   ```powershell
   $env:ARDUINO_NETWORK_PROXY = $env:HTTPS_PROXY
   ```
   然后顺序执行 `core update-index` 和 `core install esp32:esp32@3.3.0`；
4. `git clone https://github.com/waveshareteam/ESP32-C6-ePaper-1.54.git EV_Setup\vendor\ESP32-C6-ePaper-1.54` 并 `git checkout c4c47b6a8001f9daa50b38912393c158371e03be`；
5. 将 `01_Arduino_Libraries\lvgl9\lvgl`、`lvgl9\lv_conf.h` 和 `OneButton` 复制到 `EV_Setup\arduino\user\libraries\`（不要同时安装 `lvgl8`）。

## 5. 常用命令（可重复执行）

> 说明：Windows 默认 PowerShell 执行策略可能禁止直接运行 `.ps1`，以下均采用 `-ExecutionPolicy Bypass`。不传 `-Port` 时会自动按 `VID_303A&PID_1001` 识别 ESP32-C6 串口。

### 编译
```powershell
powershell -ExecutionPolicy Bypass -File d:\Projects\ESP32C6-epaper\EV_Setup\scripts\build.ps1 `
  -SketchPath d:\Projects\ESP32C6-epaper\EV_Setup\sketches\02_hw_diagnostics
```

### 烧录并校验（默认 921600，不稳定时改 `-UploadSpeed 115200`）
```powershell
powershell -ExecutionPolicy Bypass -File d:\Projects\ESP32C6-epaper\EV_Setup\scripts\upload.ps1 `
  -SketchPath d:\Projects\ESP32C6-epaper\EV_Setup\sketches\02_hw_diagnostics `
  -Port COM6
```

### 串口监视（115200，可带复位与日志保存）
```powershell
powershell -ExecutionPolicy Bypass -File d:\Projects\ESP32C6-epaper\EV_Setup\scripts\monitor.ps1 `
  -Port COM6 -BaudRate 115200 -ResetOnOpen `
  -LogFile d:\Projects\ESP32C6-epaper\EV_Setup\logs\serial_manual.log
```

## 6. 原厂 Flash 备份与恢复方法

- **备份文件**：`D:\Projects\ESP32C6-epaper\EV_Setup\backups\factory_flash_16MB_20261221_134542.bin`
- **文件大小**：`16777216` 字节（完整 16MB，`0x00000000`–`0x01000000`）
- **SHA256**：`733d11145e3adc16d87796c07c47dfdf990dab5dbcdf0b3b4478ae9bfeaa6ac4`

### 方式一：使用恢复脚本（自动校验 SHA256 与 16MB 大小）
```powershell
# 1. 先试运行确认路径
powershell -ExecutionPolicy Bypass -File d:\Projects\ESP32C6-epaper\EV_Setup\scripts\restore_flash.ps1 `
  -BackupBinPath d:\Projects\ESP32C6-epaper\EV_Setup\backups\factory_flash_16MB_20261221_134542.bin

# 2. 实际写回 Flash（保留原镜像 flash_mode/freq/size 头信息）
powershell -ExecutionPolicy Bypass -File d:\Projects\ESP32C6-epaper\EV_Setup\scripts\restore_flash.ps1 `
  -BackupBinPath d:\Projects\ESP32C6-epaper\EV_Setup\backups\factory_flash_16MB_20261221_134542.bin `
  -Port COM6 -Baud 921600 -ConfirmRestore
```

### 方式二：直接调用项目内置 `esptool.exe`
```powershell
& "d:\Projects\ESP32C6-epaper\EV_Setup\arduino\data\packages\esp32\tools\esptool_py\5.0.0\esptool.exe" `
  --chip esp32c6 --port COM6 --baud 921600 --before default_reset --after hard_reset `
  write-flash --flash-mode keep --flash-freq keep --flash-size keep `
  0x0 "d:\Projects\ESP32C6-epaper\EV_Setup\backups\factory_flash_16MB_20261221_134542.bin"
```
若 921600 波特率写回不稳定，将 `--baud 921600` 改为 `--baud 115200`；若串口无法自动进入下载模式，按住 `BOOT` 键不放再短按复位（或重新插拔 USB）后执行命令。
