# STM32F407 IoT Edge Gateway

基于 **STM32F407ZGT6 开发板** 的物联网边缘网关固件。项目使用 FreeRTOS 组织任务，通过 ESP8266 连接巴法云 MQTT，支持传感器采集、LVGL 仪表盘、断网数据缓存、独立 Bootloader 和 OTA 升级。

## 主要功能

- **温湿度采集**：DHT11，PD3 单总线。
- **超声波测距**：HC-SR04，TIM2_CH3 双边沿输入捕获，支持无回波超时恢复。
- **云端通信**：ESP8266 AT 指令、USART6、MQTT 3.1.1，支持周期上报和远程命令。
- **本地仪表盘**：FSMC LCD、LVGL 8，包含概览、云端、系统和传感器四页。
- **断网续传**：W25Q128 尾部 4MB 环形缓存，掉电后可继续补传。
- **OTA 升级**：独立 Bootloader、W25Q 固件暂存、CRC32 校验和掉电续搬。
- **系统保护**：FreeRTOS 任务运行监控、IWDG 独立看门狗。
- **本地控制**：按键控制 LED、蜂鸣器和 LCD 翻页。

## 硬件资源

| 模块 | 接口/引脚 | 说明 |
|---|---|---|
| ESP8266 | USART6：PC6/PC7 | 115200 8N1，连接 2.4GHz WiFi |
| DHT11 | PD3 | 数据脚需要合适的上拉 |
| HC-SR04 TRIG | PB11 | GPIO 输出 |
| HC-SR04 ECHO | PB10 | TIM2_CH3 输入捕获 |
| W25Q128 | SPI1：PB3/PB4/PB5，CS=PG8 | 断网缓存和 OTA 暂存 |
| AT24C02 | PB8/PB9 | 软件 I2C，保存触摸校准等参数 |
| LCD | FSMC | 320×240，LVGL 四页界面 |
| 调试串口 | USART1：PA9/PA10 | 115200 8N1 |
| 程序烧录 | SWD：PA13/PA14 | ST-Link |

**超声波电平注意：**如果 HC-SR04 使用 5V 供电，ECHO 必须先分压再连接 PB10，例如 `ECHO — 1kΩ — PB10 — 2kΩ — GND`。如果模块明确支持 3.3V 供电，可以使用 3.3V 并直连 ECHO。

## 工程结构

```text
IoTEdgeGateway/
├─ App/
│  ├─ Core/             任务、按键、传感器采集、发布订阅
│  ├─ Config/           功能开关与私有配置模板
│  ├─ Cloud/            巴法云、JSON、网络通道
│  ├─ Storage/          断网缓存
│  ├─ Ota/              应用侧 OTA、CRC 与元数据
│  └─ Gui/              LVGL 页面
├─ BSP/
│  ├─ System/           GPIO、UART、IWDG
│  ├─ Sensors/          DHT11、超声波
│  ├─ Connectivity/     ESP8266
│  ├─ Display/          LCD、触摸
│  └─ Storage/          W25Q、AT24C02、外部 SRAM
├─ Bootloader/          独立 Bootloader 与构建脚本
├─ Core/                CubeMX 启动与外设配置
├─ Drivers/             STM32 HAL 与 CMSIS
├─ FreeRTOS/            FreeRTOS 内核与移植层
├─ ThirdParty/          LVGL、cJSON
├─ tools/               OTA 固件服务器
├─ build.bat            命令行编译（自动定位工具链，输出 build/）
├─ flash.bat            编译并通过 ST-LINK 烧录应用
└─ flash_ota.ps1        PowerShell 一键编译与分区烧录脚本
```

## 私有配置

真实 WiFi 密码和 MQTT 私钥不会纳入版本管理。首次使用请复制模板：

```powershell
Copy-Item App/Config/app_secrets.example.h App/Config/app_secrets.h
```

然后编辑 `App/Config/app_secrets.h`：

```c
#define WIFI_SSID          "你的2.4GHz WiFi名称"
#define WIFI_PASS          "你的WiFi密码"
#define BEMFA_UID          "你的巴法云私钥"
#define BEMFA_TOPIC        "你的MQTT主题"
```

`App/Config/app_secrets.h` 已被 `.gitignore` 忽略。仓库中的 `app_secrets.example.h` 仅包含占位符。

## 构建

### STM32CubeIDE

1. 导入工程根目录。
2. 使用项目中的 `IoTEdgeGateway.ioc` 检查引脚和外设配置。
3. 构建 Application。
4. Bootloader 使用独立的构建脚本生成。

CubeMX 重新生成代码前，请启用 **Keep User Code when re-generating**。LVGL 和 cJSON 位于 `ThirdParty`，不属于 CubeMX 管理的中间件目录。

### 命令行编译（Windows）

根目录提供两个批处理脚本，自动定位 ARM GCC 工具链：

```bat
build.bat          REM 仅编译，生成 build\IoTEdgeGateway.elf / .hex / .bin
flash.bat          REM 若产物缺失则先编译，再通过 ST-LINK 烧录应用
```

工具链查找顺序：环境变量 `GCC_PATH` → `PATH` 中的 `arm-none-eabi-gcc` → 常见 STM32CubeIDE 安装目录。烧录器查找顺序：环境变量 `STLINK_CLI` → `PATH` → STM32CubeProgrammer / ST-LINK Utility 标准安装目录。

Bootloader 仍使用独立脚本构建：

```powershell
powershell.exe -ExecutionPolicy Bypass -File Bootloader/build_boot.ps1
```

## 烧录与 OTA 分区

| 区域 | 地址/大小 |
|---|---|
| Bootloader | `0x08000000`，64KB |
| Application | `0x08010000`，960KB |
| W25Q OTA 元数据 A/B | `0x00100000` / `0x00101000` |
| W25Q OTA 暂存区 | `0x00200000`，2MB |
| W25Q 断网缓存 | `0x00C00000`，4MB |

烧录脚本：

```powershell
# 编译并烧录 Bootloader + Application
./flash_ota.ps1

# 日常只更新 Application
./flash_ota.ps1 -AppOnly

# 仅检查命令，不连接硬件
./flash_ota.ps1 -DryRun
```

## MQTT 数据与命令

设备向 `<TOPIC>/up` 发布数据，并订阅 `<TOPIC>` 接收命令。

上行示例：

```json
{"id":"12","params":{"temp":"26.0","humi":"55.0","dist":"45 cm"}}
```

传感器无效时使用 `null` 字符串，例如 `"dist":"null"`。下行示例：

```json
{"cmd":"led","value":1}
{"cmd":"beep","value":"on"}
{"cmd":"interval","value":30}
```

巴法云免费套餐存在上报频率限制，默认上报周期为 10 秒，可通过 `interval` 在 10～300 秒之间调整。

## OTA 固件服务器

在能够访问设备的电脑或服务器上运行：

```powershell
python tools/ota_server.py --host 192.168.1.100 --port 9000 --file build/IoTEdgeGateway.bin
```

其中 `--host` 必须替换为设备实际能够访问的局域网地址。脚本会输出固件大小、CRC32 和可下发的 OTA JSON 命令。设备校验成功并写入 READY 元数据后复位，由 Bootloader 完成搬运。

## 断网续传

- W25Q 尾部 4MB 使用 256B 定长记录，共 16384 个槽位。
- 采用 WRITING → COMMITTED 两步提交，并带 CRC 校验。
- 补传成功后标记 SENT，保证至少一次投递。
- 上电扫描记录头恢复队列，无需单独保存读写指针。
- 缓存满时保留旧数据并丢弃新数据，同时累计 dropped 计数。

## 使用注意

- ESP8266 只能连接 2.4GHz WiFi。
- 超声波 5V 工作时必须处理 ECHO 电平。
- DHT11 故障不会阻止超声波数据独立显示和上报。
- 当前公开版本不包含本地过程记录、调试启动配置、RAM 调试链接脚本或任何真实网络凭据。
