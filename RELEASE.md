# v0.15 · STM32F407ZGT6 以太网固件

适配启明欣欣 F407ZGT6 V6.1，1 MiB 内部 Flash、W25Q128、LAN8720、FSMC LCD 和外部 SRAM。B1 拨至 ON，STM32 `192.168.10.2/24` 直连 RK `192.168.10.1/24`。

## 从 v0.14 升级

- 固件仅保留以太网，移除 ESP8266、USART6 和档位切换，释放 PC6/PC7。PA2 继续用于 ETH_MDIO，RS485 保持关闭。
- `vNetworkTask` 独占 lwIP，MQTT、SNTP、诊断、命令与遥测共用轮询入口，OTA 下载期间继续轮询。
- MQTT 主题、客户端 ID、AT24C02 上报周期记录、W25Q 缓存和 OTA2 `chunk1` 兼容原网口固件。下行需携带正整数 `cmd_id`，示例见 [README](README.md)。
- 已安装配套 OTA2 Bootloader 时，日常只更新 `0x08010000` 的应用。不要全片擦除。

## 首次烧录

1. 先启动 broker 和网关。断电接好 ST-Link 的 SWDIO、SWCLK、GND，按探针说明接电压参考，避免多个电源同时供电。上电后在 STM32CubeProgrammer 选 SWD。
2. 新板或 OTA1 板先烧配套 Bootloader（`0x08000000`），再烧应用（`0x08010000`）。分别下载、校验，完成后复位。OTA1 与 OTA2 元数据不兼容。
3. USART1 115200 8N1 查看启动；首次启动按 LCD 提示校准触摸。检查 MQTT 在线、设备诊断版本、三种传感器和命令回执。

## 自行编译

Windows，使用不含空格和特殊字符的短路径。验证工具链：STM32CubeIDE 2.2.0 内置 Arm GNU 14.3.1，STM32CubeProgrammer CLI 2.23。自动查找失败时将 `GCC_PATH` 指向工具链 bin 目录，`STLINK_CLI` 指向烧录器 CLI 的完整路径。

```powershell
if (!(Test-Path App/Config/app_secrets.h)) { Copy-Item App/Config/app_secrets.example.h App/Config/app_secrets.h }
notepad App/Config/app_secrets.h
```

填写 `EDGE_MQTT_PASS`（网关的 `DEVICE_PASS`），核对 `EDGE_MQTT_HOST`、`EDGE_MQTT_USER` 和主题。不要提交私有头文件或公开含真实凭据的镜像。

```powershell
.\build.bat
powershell -NoProfile -ExecutionPolicy Bypass -File .\Bootloader\build_boot.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\flash_ota.ps1 -AppOnly -NoBuild -DryRun
```

分别出现 `BUILD OK`、`BOOT BUILD OK` 后核对预演路径。实际烧录去掉 `-DryRun`。新板安装两份镜像时去掉 `-AppOnly`。`build.bat` 会清空 `build`，请先保存旧固件。

## 后续 OTA

已装 OTA2 的板子只上传 `build/IoTEdgeGateway.bin`（最大 960 KiB）。网页「固件 OTA」选择固件版本并核对大小、CRC32；保持供电和网络，等「启动已确认」，再检查最新诊断和采样。100% 表示传输完成。试运行满 20 秒且 MQTT、采样和诊断满足条件才确认；确认前复位会尝试回滚。查看串口 `[BOOT] rollback done` 和网关 `rolled_back`。若无法上线，检查账号、B1、ACL 与网线，必要时用 SWD 恢复配套固件。

## v0.15 验证记录

CubeIDE Debug/Release 使用示例配置构建通过。现场配置构建的应用为 447152 字节，ST-LINK 应用区烧录回读一致。64 KiB Bootloader 区烧录前后 CRC32 均为 `0xA8A5C7AD`。RK3568 上报 `v0.15`，原 5 秒周期保留，遥测、诊断、授时和 `interval` 命令回执正常。网络主机回归、分块发送测试和 Bootloader 仿真通过。本次未做实板 OTA 搬运、试运行及回滚测试。

## 历史发布：v0.13-ota2

配套 [RK3568 部署指南](https://github.com/Zeusmom/RK3568-Iot-GateWay/blob/v0.13-ota2/DEPLOY.md)。两端使用同名标签，设备上报 `v0.13`。下表仅对应该历史发布包：

| 发布文件 | 起始地址 | 字节 | CRC32 |
|---|---|---:|---|
| `Bootloader.bin` | `0x08000000` | 4072 | `0x4EFA4F87` |
| `IoTEdgeGateway-v0.13-lab.bin` | `0x08010000` | 445000 | `0x3A60EA4B` |

用 `Get-FileHash .\*.bin -Algorithm SHA256` 对照该发布包的 `SHA256SUMS`。公开应用使用实验账号，仅供隔离演示。**不要将实验镜像 OTA 到使用其他密码的设备**，否则会失去 MQTT 连接。实测的私有 v0.13（445968 B、`0xEC5B9B4D`）包含现场配置，不公开。构建路径映射和配置差异会影响文件大小。
