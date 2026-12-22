# STM32F407 IoT Edge Gateway

基于 **STM32F407ZGT6 开发板** 的物联网边缘网关固件。项目使用 FreeRTOS 组织采集、界面、上云与喂狗任务，板载 I2C2 传感器组 + RS485 工业温湿度变送器（Modbus RTU 主站），通过 ESP8266 接入巴法云 MQTT，提供 LVGL 仪表盘、本地网页仪表盘、断网数据缓存、独立看门狗和带 CRC32 校验的 OTA 升级。

## 主要功能

- **多传感器采集**：AHT20（温湿度）、BMP280（气压）、BH1750（光照）、GUVA-S12SD（紫外线），500ms 采样周期。
- **RS485 工业变送器**：板载 MAX485 接 USART2，Modbus RTU 主站读取 KTH2-R（0x0300 温度 / 0x0301 湿度），PG6 控制收发方向，超时重试、失败上报 `null`。
- **云端通信**：ESP8266 AT 指令、USART6、MQTT 3.1.1，巴法云基础主题上下行，支持周期上报和远程命令。
- **本地仪表盘**：FSMC LCD、LVGL 8，包含概览、控制、报警、云端、系统五页，触摸与按键均可操作。
- **网页仪表盘**：`tools/web` 提供 FastAPI + WebSocket 页面，支持本地 mosquitto 与巴法云两种模式，实时曲线与远程控制。
- **断网续传**：W25Q128 尾部 4MB 环形缓存，掉电后可继续补传。
- **OTA 升级**：独立 Bootloader、W25Q 固件暂存、CRC32 校验和掉电续搬。
- **系统保护**：FreeRTOS 任务运行监控、IWDG 独立看门狗。

## 硬件资源

| 模块 | 接口/引脚 | 说明 |
|---|---|---|
| ESP8266 | USART6：PC6/PC7 | 115200 8N1，连接 2.4GHz WiFi |
| AHT20 | I2C2：PB10/PB11，地址 0x38 | 板载温湿度 |
| BMP280 | I2C2：PB10/PB11，地址 0x76/0x77 | 气压（Q24.8 定点补偿后转 Pa） |
| BH1750 | I2C2：PB10/PB11，地址 0x23 | 光照强度 lx |
| GUVA-S12SD | ADC1_IN14：PC4 | 紫外线指数 |
| RS485 KTH2-R | USART2：PA2/PA3，DE=PG6，端子 P4 | P15 装 1-2、3-4 跳线；变送器需 7~30V 独立供电并与板子共地 |
| W25Q128 | SPI1：PB3/PB4/PB5，CS=PG8 | 断网缓存和 OTA 暂存 |
| AT24C02 | PB8/PB9 | 软件 I2C，保存触摸校准等参数 |
| LCD | FSMC | 320×240，LVGL 五页界面 |
| 调试串口 | USART1：PA9/PA10 | 115200 8N1 |
| 程序烧录 | SWD：PA13/PA14 | ST-Link |

**RS485 接线注意：**变送器为四线制（VCC/GND/A/B），VCC 支持 7~30V；板载 MAX485 非隔离，变送器 GND 必须与开发板 GND 共地。若通信超时，先对调 A/B 两线，不同厂家丝印定义可能相反。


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
│  ├─ Sensors/          AHT20、BMP280、BH1750、GUVA-S12SD、RS485/KTH2-R
│  ├─ Connectivity/     ESP8266
│  ├─ Display/          LCD、触摸
│  └─ Storage/          W25Q、AT24C02、外部 SRAM
├─ Bootloader/          独立 Bootloader 与构建脚本
├─ Core/                CubeMX 启动与外设配置
├─ Drivers/             STM32 HAL 与 CMSIS
├─ FreeRTOS/            FreeRTOS 内核与移植层
├─ ThirdParty/          LVGL、cJSON
├─ tools/               OTA 固件服务器、网页仪表盘（tools/web）
├─ build.bat            命令行编译（自动定位工具链，输出 build/）
├─ flash.bat            编译并通过 ST-LINK 烧录应用
└─ flash_ota.ps1        PowerShell 一键编译与分区烧录脚本
```

## 私有配置

真实 WiFi 密码和 MQTT 私钥不会纳入版本管理。首次使用请复制模板：

```powershell
Copy-Item App/Config/app_secrets.example.h App/Config/app_secrets.h
```

然后编辑 `App/Config/app_secrets.h`，里面有两档云端配置（GUI 云端页可运行时切换，选择结果存 AT24C02）：

```c
/* 档位 0：K1 MINI 局域网 mosquitto（上电默认） */
#define EDGE_MQTT_HOST     "192.168.1.205"
#define EDGE_MQTT_PORT     1883
#define EDGE_MQTT_CLIENT   "stm32-edgegw"
#define EDGE_MQTT_TOPIC    "edge/property"

/* 档位 1：巴法云（clientId 必须是私钥 UID） */
#define CLOUD_MQTT_HOST    "mqtt.bemfa.com"
#define CLOUD_MQTT_PORT    9501
#define CLOUD_MQTT_CLIENT  "你的巴法云私钥"
#define CLOUD_MQTT_TOPIC   "你的MQTT主题"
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

设备向基础主题 `<TOPIC>` 发布数据，并订阅同一主题接收命令。巴法云只路由控制台创建的基础主题，发到 `<TOPIC>/up` 的消息不会投递给任何订阅者，因此上下行统一使用基础主题。

上行示例（板载 AHT20 + RS485 外部探头）：

```json
{"id":"12","params":{"temp":"8.7","humi":"51.7","lux":"2","uv":"0.1","press":"1017.4","temp_ext":"10.7","humi_ext":"41.7"}}
```

- `temp`/`humi`：板载 AHT20 温湿度（℃，%RH）
- `temp_ext`/`humi_ext`：RS485 变送器 KTH2-R 温湿度（℃，%RH）
- `lux`：BH1750 光照（lx）；`uv`：GUVA-S12SD 紫外线指数；`press`：BMP280 气压（hPa）
- 任一通道采样失败时对应字段为字符串 `"null"`，不影响其它通道

下行示例：

```json
{"cmd":"led","value":1}
{"cmd":"beep","value":"on"}
{"cmd":"interval","value":30}
```

巴法云免费套餐存在上报频率限制，默认上报周期为 10 秒，可通过 `interval` 在 10～300 秒之间调整。板内采样周期为 500ms，只影响 LCD 与报警响应，不影响云端上报节奏。

## 网页仪表盘

`tools/web` 提供本地网页仪表盘，同时兼容本地 mosquitto 与巴法云两种 broker，无需修改代码即可切换：

```bat
tools\web\start.bat          REM 本地 mosquitto 模式（自动拉起 broker）
tools\web\start_bemfa.bat    REM 巴法云模式（脚本含私钥，已被 .gitignore 忽略）
```

浏览器打开 `http://127.0.0.1:8000`，页面通过 WebSocket 接收 MQTT 数据并展示实时曲线，支持 LED、蜂鸣器、上报周期控制下发。broker 参数通过环境变量 `MQTT_HOST` / `MQTT_PORT` / `MQTT_TOPIC` / `MQTT_CLIENT_ID` 配置。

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
- RS485 使用前必须装 P15 的 1-2、3-4 跳线帽，P14（RS232 使能）保持断开。
- KTH2-R 需要 7~30V 独立供电，且 GND 与开发板共地；A/B 无响应时先对调两线。
- 任一传感器故障不会阻止其它通道独立显示和上报，对应字段自动变为 `null`。
- 当前公开版本不包含本地过程记录、调试启动配置、RAM 调试链接脚本或任何真实网络凭据。
