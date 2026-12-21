# ESP32C6-epaper

微雪 **Waveshare ESP32-C6-ePaper-1.54** 开发工程，当前所有环境搭建、验证脚本、测试固件与实测日志统一组织在 [`EV_Setup/`](EV_Setup/) 下。

## 文档入口

- 环境说明、工具链下载地址与恢复方法：[`EV_Setup/README.md`](EV_Setup/README.md)
- 硬件连通性测试报告：[`EV_Setup/HARDWARE_TEST_REPORT.md`](EV_Setup/HARDWARE_TEST_REPORT.md)

## 仓库同步策略

为避免仓库臃肿，本仓库**只同步必要文件**：

- **已同步（纳入 Git）**：
  - `.gitignore`、根 `README.md`、`EV_Setup/README.md`、`EV_Setup/HARDWARE_TEST_REPORT.md`
  - `EV_Setup/arduino/arduino-cli.yaml.template`（路径模板）
  - `EV_Setup/scripts/`（含一键重建脚本 `setup_env.ps1` 及编译/烧录/监视/备份/恢复脚本）
  - `EV_Setup/sketches/`（`01_serial_baseline`、`02_hw_diagnostics`、`03_mic_spk_test`）
  - `EV_Setup/logs/`（安装、芯片信息、备份、编译、烧录与串口实测日志）
  - `EV_Setup/backups/*.sha256`（原厂 16MB 镜像校验文件）
- **未同步（由 `.gitignore` 排除，在新终端按文档下载还原）**：
  - `EV_Setup/tools/`（Arduino CLI 可执行文件）
  - `EV_Setup/arduino/data/`、`downloads/`、`user/`、`arduino-cli.yaml`（ESP32 Core 3.3.0、工具链缓存、配套库及本机绝对路径配置）
  - `EV_Setup/vendor/`（微雪官方仓库副本，避免嵌套 `.git`）
  - `EV_Setup/build/`（编译产物）
  - `EV_Setup/backups/*.bin`（16MB 原始 Flash 备份镜像，仅保留在原机本地）

## 新终端快速开始

1. 克隆本仓库后，执行一键环境初始化脚本（自动下载并校验 Arduino CLI 1.5.1、ESP32 Core 3.3.0、官方仓库 `c4c47b6` 及 LVGL 9.3.0 / OneButton 2.6.2）：

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\EV_Setup\scripts\setup_env.ps1
   ```

2. 各组件官方下载地址与手动安装步骤详见 [`EV_Setup/README.md`](EV_Setup/README.md#4-安装包与依赖下载地址其他终端复现环境)。
