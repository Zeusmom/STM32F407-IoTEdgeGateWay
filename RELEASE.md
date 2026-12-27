# v0.13-ota2 · STM32F407ZGT6 网口版

配套 [RK3568 部署指南](https://github.com/Zeusmom/RK3568-Iot-GateWay/blob/v0.13-ota2/DEPLOY.md)。两端使用同名标签，设备上报 `v0.13`。适配启明欣欣 F407ZGT6 V6.1，1 MiB 内部 Flash、W25Q128、LAN8720、FSMC LCD 和外部 SRAM。B1 拨至 ON，STM32 `192.168.10.2/24` 直连 RK `192.168.10.1/24`。

| 发布文件 | 起始地址 | 字节 | CRC32 |
|---|---|---:|---|
| `Bootloader.bin` | `0x08000000` | 4072 | `0x4EFA4F87` |
| `IoTEdgeGateway-v0.13-lab.bin` | `0x08010000` | 445000 | `0x3A60EA4B` |

用 `Get-FileHash .\*.bin -Algorithm SHA256` 对照 `SHA256SUMS`。公开应用使用实验账号 `stm32` / `OTA2-LAB-ONLY`，仅供隔离演示。**不要将实验镜像 OTA 到使用其他密码的设备**，否则会失去 MQTT 连接。实测的私有 v0.13（445968 B、`0xEC5B9B4D`）包含现场配置，不公开。构建路径映射和配置差异会影响文件大小。

## 首次烧录

1. 先启动 broker 和网关。断电接好 ST-Link 的 SWDIO、SWCLK、GND，按探针说明接电压参考，避免多个电源同时供电。上电后在 STM32CubeProgrammer 选 SWD。
2. 新板或 OTA1 板先烧配套 Bootloader，再烧应用。按表中地址分别下载、校验，完成后复位。不要用整片擦除去单独更新应用。OTA1 与 OTA2 元数据不兼容。
3. USART1 115200 8N1 查看启动；首次启动按 LCD 提示校准触摸。检查 MQTT 在线、设备诊断版本、三种传感器和 LED 命令回执。

## 自行编译

Windows，使用不含空格和特殊字符的短路径。验证工具链：STM32CubeIDE 2.2.0 内置 Arm GNU 14.3.1，STM32CubeProgrammer CLI 2.23。自动查找失败时将 `GCC_PATH` 指向工具链 bin 目录，`STLINK_CLI` 指向烧录器 CLI 的完整路径。

```powershell
if (!(Test-Path App/Config/app_secrets.h)) { Copy-Item App/Config/app_secrets.example.h App/Config/app_secrets.h }
notepad App/Config/app_secrets.h
```

填写 `EDGE_MQTT_PASS`（网关的 `DEVICE_PASS`），核对 `EDGE_MQTT_HOST`、`EDGE_MQTT_USER` 和主题。`app_config.h` 选 `APP_NET_ETH=1`。公开实验包只将模板中 `YOUR_BROKER_PASS` 替换为上述实验密码。不要提交私有头文件或公开含真实凭据的镜像。

```powershell
.\build.bat
powershell -NoProfile -ExecutionPolicy Bypass -File .\Bootloader\build_boot.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\flash_ota.ps1 -NoBuild -DryRun
```

分别出现 `BUILD OK`、`BOOT BUILD OK` 后核对预演路径。实际烧录去掉 `-DryRun`。`build.bat` 会清空 `build`，请先保存旧固件。预编译文件可直接用图形界面烧录。

## 后续 OTA

已装 OTA2 的板子只上传 `build/IoTEdgeGateway.bin`（最大 960 KiB）。网页「固件 OTA」选择固件版本并核对大小、CRC32；保持供电和网络，等「启动已确认」，再检查最新诊断和采样。100% 表示传输完成。试运行满 20 秒且 MQTT、采样和诊断满足条件才确认；确认前复位会尝试回滚。查看串口 `[BOOT] rollback done` 和网关 `rolled_back`。若无法上线，检查账号、B1、ACL 与网线，必要时用 SWD 恢复配套固件。
