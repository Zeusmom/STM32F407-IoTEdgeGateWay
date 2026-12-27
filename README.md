# STM32F407 IoT Edge Gateway

**v0.13-ota2 网口版**：[烧录与构建说明](RELEASE.md) · [配套 RK3568 网关、Web 与 Qt](https://github.com/Zeusmom/RK3568-Iot-GateWay/releases/tag/v0.13-ota2)

预编译应用只供隔离实验网络使用。已有设备请核对 MQTT 凭据，用自己的 `app_secrets.h` 构建后再 OTA。

基于 **STM32F407ZGT6 开发板** 的物联网边缘网关固件。项目使用 FreeRTOS 组织采集、界面、上云与喂狗任务，板载 I2C2 传感器组 + RS485 工业温湿度变送器（Modbus RTU 主站），提供 **以太网 LwIP / ESP8266 WiFi 两种上云形态**（一个宏切换），并配套 LVGL 仪表盘、本地网页仪表盘、断网数据缓存、独立看门狗和带 CRC32 校验的 OTA 升级。

## 主要功能

- **多传感器采集**：AHT20（温湿度）、BMP280（气压）、BH1750（光照），500ms 采样周期。
- **RS485 工业变送器**：Modbus RTU 主站读取 KTH2-R（0x0300 温度 / 0x0301 湿度），PG6 控制收发方向，超时重试、失败上报 `null`。
- **双形态上云**（`APP_NET_ETH` 切换）：
  - **网口版**：LwIP 协议栈 + 板载 LAN8720A（RMII），静态 IP 直连 RK3568 边缘服务器上的 mosquitto，硬件校验和关闭、发送失败自恢复；
  - **WiFi 版**：ESP8266 AT 指令、USART6、MQTT 3.1.1，巴法云基础主题上下行，GUI 可在「RK3568 / 巴法云」两档间切换并掉电记忆。
- **统一主题与报文**：两个形态都使用 `edge/property` 主题与 `{"id","ts","ms","params"}` 结构（`ms` 为秒内毫秒），上位机无需区分来源。
- **时间同步**：WiFi 版用 ESP8266 AT 通道查 NTP；网口版用 lwIP 原生 SNTP 向 RK3568 自带的 ntpd（`192.168.10.1:123`）对时，不依赖 RK 开 IP 转发/NAT。上电对时一次，之后每 60 秒校准一次，报文带 `ts`（UTC 秒）+ `ms`（秒内毫秒）。
- **本地仪表盘**：FSMC LCD、LVGL 8，包含概览、控制、报警、云端、系统五页，触摸与按键均可操作。
- **网页仪表盘**：`tools/web` 提供 FastAPI + WebSocket 页面，支持本地 mosquitto 与巴法云两种模式，实时曲线与远程控制。
- **断网续传**：W25Q128 尾部 4MB 环形缓存，掉电后可继续补传。
- **OTA 升级**：独立 Bootloader、W25Q 固件暂存和备份、CRC32 校验、首次启动确认和失败回滚；WiFi 版走 ESP8266 AT 通道、网口版走 lwIP raw TCP。
- **系统保护**：FreeRTOS 任务运行监控、IWDG 独立看门狗。

## 硬件资源

| 模块 | 接口/引脚 | 说明 |
|---|---|---|
| ESP8266 | USART6：PC6/PC7 | 115200 8N1，连接 2.4GHz WiFi（仅 WiFi 版；RX 需 B1 拨码让出 PA1） |
| 以太网 | RMII：PA1/PA2/PA7/PC1/PC4/PC5/PG11/PG13/PG14，PHY=LAN8720A | 静态 IP 直连 RK3568（仅网口版；B1 拨码 ON） |
| AHT20 | I2C2：PB10/PB11，地址 0x38 | 板载温湿度 |
| BMP280 | I2C2：PB10/PB11，地址 0x76/0x77 | 气压（Q24.8 定点补偿后转 Pa） |
| BH1750 | I2C2：PB10/PB11，地址 0x23 | 光照强度 lx |
| RS485 KTH2-R | USART2：PA2/PA3，DE=PG6，端子 P4 | **仅 WiFi 版可用**；USART2 在 `bsp_rs485.c` 内自行初始化（CubeMX 中已禁用） |
| W25Q128 | SPI1：PB3/PB4/PB5，CS=PG8 | 断网缓存和 OTA 暂存 |
| AT24C02 | PB8/PB9 | 软件 I2C，保存触摸校准、周期与云端档位 |
| LCD | FSMC | 320×240，LVGL 五页界面 |
| 调试串口 | USART1：PA9/PA10 | 115200 8N1 |
| 程序烧录 | SWD：PA13/PA14 | ST-Link |

**B1 拨码（关键）**：决定 PA1 归属——`ON` 给 LAN8720A 的 REF_CLK（网口可用），另一侧给 ESP8266 RX（WiFi 可用）。**以太网与 WiFi 由该拨码硬件互斥**，改形态必须同时改拨码，否则表现为「能发不能收」：MAC 能出帧，但 RX 没有时钟，`rx/irq` 恒为 0，TCP 永远连不上。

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
│  ├─ Sensors/          AHT20、BMP280、BH1750、RS485/KTH2-R（网口版 RS485 不编译）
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
/* 档位 0：本地边缘服务器 mosquitto（网口版固定使用；直连时为 RK 网口A 地址） */
#define EDGE_MQTT_HOST     "192.168.10.1"
#define EDGE_MQTT_PORT     1883
#define EDGE_MQTT_CLIENT   "stm32-edgegw"
#define EDGE_MQTT_TOPIC    "edge/property"
#define EDGE_MQTT_CMD_TOPIC "edge/cmd"     // 下行命令独立主题，避免上行回环
#define EDGE_MQTT_USER     "stm32"         // broker 鉴权账号（留空/不定义则匿名）
#define EDGE_MQTT_PASS     "你的broker密码"

/* 档位 1：巴法云（仅 WiFi 版可选，clientId 必须是私钥 UID） */
#define CLOUD_MQTT_HOST    "mqtt.bemfa.com"
#define CLOUD_MQTT_PORT    9501
#define CLOUD_MQTT_CLIENT  "你的巴法云私钥"
#define CLOUD_MQTT_TOPIC   "你的MQTT主题"
```

> WiFi 版若要连本地 mosquitto，把 `EDGE_MQTT_HOST` 改成 RK3568 的**无线**地址；网口版则保持有线侧地址（默认 `192.168.10.1`）。

`App/Config/app_secrets.h` 已被 `.gitignore` 忽略。仓库中的 `app_secrets.example.h` 仅包含占位符。

## 构建

### STM32CubeIDE

1. 导入工程根目录。
2. 使用项目中的 `IoTEdgeGateway.ioc` 检查引脚和外设配置。
3. 构建 Application。
4. Bootloader 使用独立的构建脚本生成。

CubeMX 重新生成代码前，请启用 **Keep User Code when re-generating**。LVGL 和 cJSON 位于 `ThirdParty`，不属于 CubeMX 管理的中间件目录。

### 形态切换（网口 / WiFi）

一个宏决定固件形态，改完重新编译烧录即可：

```c
// App/Config/app_config.h
#define APP_NET_ETH   1   /* 1 = 网口版（LwIP），0 = WiFi 版（ESP8266 AT） */
```

| | 网口版 `1` | WiFi 版 `0` |
|---|---|---|
| 上云通道 | LwIP + LAN8720A，静态 `192.168.10.2` | ESP8266 + AT 指令 |
| 云端页 | 无档位按钮，提示「巴法云不可用」 | RK3568 / 巴法云 / 确认 |
| RS485 | 编译排除（PA2 让位于 ETH_MDIO） | 可用 |
| B1 拨码 | **ON**（PA1 → REF_CLK） | 拨到 ESP8266 侧 |
| 参考体积 | 约 367KB | 约 327KB |

**注意**：两种形态的差异不只是软件，`B1` 拨码必须同步切换，否则会出现「能发不能收」。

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
| W25Q 应用备份 | `0x00400000`，960KiB |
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
{"id":"12","ts":1798008101,"ms":490,"params":{"temp":"8.7","humi":"51.7","lux":"2","press":"1017.4","temp_ext":"10.7","humi_ext":"41.7"}}
```

- `ts`：UTC 秒（整数），仅在 RTC 已完成授时时出现；上位机可用它对齐时间轴
- `ms`：秒内毫秒（0~999）。RTC 只到秒，毫秒由「SNTP 授时 tick 锚点 + 已走整秒」推算，网关拼成 `ts + ms/1000` 存库
- `temp`/`humi`：板载 AHT20 温湿度（℃，%RH）
- `temp_ext`/`humi_ext`：RS485 变送器 KTH2-R 温湿度（℃，%RH）
- `lux`：BH1750 光照（lx）；`press`：BMP280 气压（hPa）
- 任一通道采样失败时对应字段为字符串 `"null"`，不影响其它通道

下行示例：

```json
{"cmd":"led","value":1}
{"cmd":"beep","value":"on"}
{"cmd":"interval","value":30}
```

默认上报周期为 2 秒（`CLOUD_PUB_MS_DEFAULT=2000`），可通过 `interval` 在 1～300 秒之间调整；巴法云免费套餐有频率限制，连巴法云时建议设到 10 秒以上。板内采样周期为 500ms，只影响 LCD 与报警响应，不影响云端上报节奏。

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

### 网口版远程 OTA（经 RK3568 下发）

网口版没有 WiFi 通道，固件服务器直接跑在 RK3568 上，由 STM32 通过 `192.168.10.0/24` 这条内网拉流：

```bash
# 1) 把新固件放到 RK
scp build/IoTEdgeGateway.bin kickpi@<RK_IP>:/home/kickpi/ota/IoTEdgeGateway.bin

# 2) RK 上重启服务器（--host 必须是 RK 与 STM32 直连网口的地址）
fuser -k 9000/tcp; cd ~/ota && setsid nohup python3 -u ota_server.py \
  --host 192.168.10.1 --port 9000 --file ~/ota/IoTEdgeGateway.bin >serve.log 2>&1 &

# 3) 通过网关 API 启动（网关会发布 edge/cmd，并启动 chunk1 服务）
curl -X POST http://127.0.0.1:8000/api/ota \
  -H 'Content-Type: application/json' -d '{"version":"v0.13"}'
```

传输协议是 `chunk1`：每块 4096 字节，帧头包含序号/偏移/长度，帧尾为 CRC32；设备写入并回读 W25Q 后返回 ACK，网关只把 ACK 的字节数计入进度，断线最多从最后确认块重连两次。最终 ACK 只在整包 CRC 和 READY 元数据回读成功后发送。

**OTA2 首次部署**：OTA2 元数据与 OTA1 不兼容。确认没有正在执行的升级后，用 SWD 一起烧录新版 Bootloader 和应用。之后只下发带 OTA2 确认逻辑的应用。旧版 v0.9 无法确认或执行 90 秒超时策略；若下发旧版，需要复位触发恢复。

串口（USART1 115200）：`[OTA] ready, reboot to apply` → `[BOOT] verify stage and backup` → `[BOOT] trial boot` → `[OTA] boot confirmed`。RK 的 `send done` 只表示传输结束。

- Bootloader 回读校验旧应用备份后，依次写入并验证两份 TESTING，再擦除应用。搬运或试运行期间复位，下次启动校验并恢复旧版。恢复中断可再次恢复。备份校验失败时停止恢复，保留片内内容。
- 网口版运行满 20 秒后，在 MQTT 在线、有 3 秒内的采样快照且诊断帧成功排入发送队列时确认。WiFi 版要求 MQTT 在线。90 秒未确认时看门狗任务触发复位；网关长时间离线也可能触发回滚。试运行期间拒绝新 OTA。网页以设备 ACK 进度显示下载，以 `testing / confirmed / rolled_back` 显示启动结果。
- `tests/ota/test_boot.c` 可在 Linux 上按文件首行编译运行，使用内存模拟两种 Flash，覆盖状态写入中断、镜像损坏及搬运和恢复时复位。实板需另测复位、断电及串口确认。

```
[OTA] retry seq=N         当前 TCP 会话中断，服务端会从最后 ACK 的块重连
[OTA] chunk crc failed    当前块校验失败，设备要求服务端重发
[OTA] W25 verify fail     W25Q 写入后回读不一致，升级立即失败且不会写 READY
```

## 断网续传

- W25Q 尾部 4MB 使用 256B 定长记录，共 16384 个槽位。
- 采用 WRITING → COMMITTED 两步提交，并带 CRC 校验。
- 网口版按上报周期缓存离线帧，实时上报与 FIFO 补传独立发送（补传最多 4 条/秒）。AHT20 失败仅温湿度为 `"null"`，其他通道继续上报。
- 网口版上行 QoS1，补传收到 Mosquitto PUBACK 才标记 SENT；中断可能重发。PUBACK 只确认 broker 接收，不代表 SQLite 已落库。在线未确认的实时帧暂存 RAM，在检测到断线前突然掉电可能丢失。
- 先更新 RK 网关再更新固件。`edge/property` 补传帧增加 `replay:true`，网关只写历史并进入北向队列，不刷新当前值或触发实时告警。
- 上电扫描记录头恢复队列，无需单独保存读写指针。
- 缓存满时保留旧数据并丢弃新数据，同时累计 dropped 计数。

## 使用注意

- ESP8266 只能连接 2.4GHz WiFi，且必须把 B1 拨码切到 ESP8266 一侧。
- 以太网依赖 B1 拨码 ON（PA1 作 REF_CLK）；网口版下 RS485 暂不可用，远程 OTA 与 NTP 授时已支持（见上节）。
- RS485 使用前必须装 P15 的 1-2、3-4 跳线帽，P14（RS232 使能）保持断开。
- KTH2-R 需要 7~30V 独立供电，且 GND 与开发板共地；A/B 无响应时先对调两线。
- 任一传感器故障不会阻止其它通道独立显示和上报，对应字段自动变为 `null`。
- 当前公开版本不包含本地过程记录、调试启动配置、RAM 调试链接脚本或任何真实网络凭据。
