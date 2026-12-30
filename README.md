# STM32F407 IoT Edge Gateway

**v0.15 · 以太网固件**：[烧录与构建说明](RELEASE.md) · [配套 RK3568 网关、Web 与 Qt](https://github.com/Zeusmom/RK3568-Iot-GateWay)

STM32F407ZGT6 通过 LAN8720A 直连 RK3568，使用 lwIP 实现 MQTT 上报、SNTP 授时与 TCP 分块升级。v0.15 移除了 ESP8266/WiFi 固件路径，释放 USART6 和 PC6/PC7。已有设备保留原来的 MQTT 配置、上报周期、断网缓存和 OTA2 分区。

## 主要功能

- **多传感器采集**：AHT20（温湿度）、BMP280（气压）、BH1750（光照），500ms 采样周期。
- **本地仪表盘**：FSMC LCD、LVGL 8，包含概览、控制、报警、云端、系统五页，触摸与按键均可操作。
- **以太网通信**：订阅确认后进入在线状态，实时上报和离线补传分别等待 QoS 1 确认。云端页显示链路、服务器、主题及缓存数量。
- **时间同步**：物理链路接通后立即查询 RK3568 的 NTP 服务（`192.168.10.1:123`），失败时依次尝试备用地址。每轮结束后等待 60 秒，链路断开时释放查询资源。SNTP 等待应答期间 MQTT 继续工作。
- **断网续传**：W25Q128 尾部 4MB 环形缓存，掉电后可继续补传。
- **OTA 升级**：独立 Bootloader、W25Q 固件暂存和备份、CRC32 校验、首次启动确认和失败回滚。
- **系统保护**：FreeRTOS 任务运行监控、IWDG 独立看门狗。

## 硬件资源

| 模块 | 接口/引脚 | 说明 |
|---|---|---|
| 以太网 | RMII：PA1/PA2/PA7/PC1/PC4/PC5/PG11/PG13/PG14，PHY=LAN8720A | 静态 IP 直连 RK3568，B1 拨码 ON |
| AHT20 | I2C2：PB10/PB11，地址 0x38 | 板载温湿度 |
| BMP280 | I2C2：PB10/PB11，地址 0x76/0x77 | 气压（Q24.8 定点补偿后转 Pa） |
| BH1750 | I2C2：PB10/PB11，地址 0x23 | 光照强度 lx |
| W25Q128 | SPI1：PB3/PB4/PB5，CS=PG8 | 断网缓存和 OTA 暂存 |
| AT24C02 | PB8/PB9 | 软件 I2C，保存触摸校准和上报周期 |
| LCD | FSMC | 320×240，LVGL 五页界面 |
| 调试串口 | USART1：PA9/PA10 | 115200 8N1 |
| 程序烧录 | SWD：PA13/PA14 | ST-Link |

**B1 必须拨到 ON**，让 PA1 接收 RMII REF_CLK。STM32 使用 `192.168.10.2/24`，RK3568 设备侧网口使用 `192.168.10.1/24`。PA2 用于 ETH_MDIO，板载 USART2/MAX485 路径保持关闭（`SENSOR_EN_RS485=0`）。启动文件保留芯片标准的 `USART6_IRQHandler` 弱向量；固件不启用该外设的时钟、引脚复用和中断。

## 工程结构

```text
IoTEdgeGateway/
├─ App/
│  ├─ Core/             任务、按键、传感器快照、RTC
│  ├─ Config/           网络参数、私有配置模板、上报周期持久化
│  ├─ Network/          vNetworkTask、network_poll
│  │  └─ Ethernet/      MQTT 会话、非阻塞 SNTP、设备诊断
│  ├─ Cloud/            命令队列与 ACK、实时与补传遥测、JSON、GUI 查询接口
│  ├─ Storage/          断网缓存
│  ├─ Ota/              应用侧 OTA、CRC 与元数据
│  └─ Gui/              LVGL 页面
├─ BSP/                 系统、传感器、显示与存储驱动
├─ Bootloader/          独立 Bootloader 与构建脚本
├─ Core/                CubeMX 启动与外设配置
├─ Drivers/             STM32 HAL 与 CMSIS
├─ FreeRTOS/            FreeRTOS 内核与移植层
├─ LWIP/                以太网接口与 lwIP 配置
├─ ThirdParty/          LVGL、cJSON
├─ tools/               主机回归测试、分块发送工具、本地仪表盘
├─ build.bat            命令行编译（自动定位工具链，输出 build/）
├─ flash.bat            编译并通过 ST-LINK 烧录应用
└─ flash_ota.ps1        PowerShell 一键编译与分区烧录脚本
```

`vNetworkTask` 独占 lwIP raw API。`network_poll()` 依次处理协议栈、MQTT 会话、授时、命令、配置落盘、遥测和诊断。MQTT 回调只将完整命令入队或记录发送结果；网络任务每轮最多执行一条命令。OTA 由任务外层循环启动，擦除扇区和接收数据期间继续轮询，避免递归下载。FreeRTOS 任务名保留 `cloud`，兼容 RK 的 `stack_words.cloud`。

## 私有配置

首次使用请复制模板，已有配置请直接核对：

```powershell
if (!(Test-Path App/Config/app_secrets.h)) { Copy-Item App/Config/app_secrets.example.h App/Config/app_secrets.h }
notepad App/Config/app_secrets.h
```

填写 `EDGE_MQTT_USER`、`EDGE_MQTT_PASS`，核对 broker（默认 `192.168.10.1:1883`）和各主题。客户端 ID 固定为 `stm32-edgegw-eth`。`App/Config/app_secrets.h` 已被 `.gitignore` 忽略。不要提交私有头文件或公开含真实凭据的镜像。

## 构建

### STM32CubeIDE

导入工程根目录，选择 Debug 或 Release 构建应用。Bootloader 使用独立脚本。当前 `IoTEdgeGateway.ioc` 未完整描述手工维护的以太网配置。用 CubeMX 重新生成前请备份工程，启用 **Keep User Code when re-generating**，并核对生成后的 RMII、lwIP、`.cproject` 和中断配置。

### 命令行编译（Windows）

```bat
build.bat          REM 仅编译，生成 build\IoTEdgeGateway.elf / .hex / .bin
flash.bat          REM 若产物缺失则先编译，再通过 ST-LINK 烧录应用
```

工具链查找顺序：环境变量 `GCC_PATH` → `PATH` 中的 `arm-none-eabi-gcc` → 常见 STM32CubeIDE 安装目录。Bootloader 仍使用独立脚本构建：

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

```powershell
# 已安装 OTA2 Bootloader：预演、日常只更新 Application
.\flash_ota.ps1 -AppOnly -NoBuild -DryRun
.\flash_ota.ps1 -AppOnly

# 新板首次安装 Bootloader + Application
.\flash_ota.ps1
```

## MQTT 数据与命令

| 方向 | 默认主题 | QoS |
|---|---|---:|
| 实时上报与历史补传 | `edge/property` | 1 |
| 设备订阅下行命令 | `edge/cmd` | 0 |
| 设备发布命令回执 | `edge/ack` | 1 |
| 设备发布诊断 | `edge/diag` | 0 |

设备只订阅命令主题。上下行主题必须分开，避免收到自身上行帧。建链和订阅总超时 15 秒，实时和补传的 PUBACK 超时各为 25 秒，重连退避 1～30 秒。收到成功的 SUBACK 后重置退避。

上行示例：

```json
{"id":"12","ts":1798008101,"ms":490,"params":{"temp":"8.7","humi":"51.7","lux":"2","press":"1017.4","temp_ext":"null","humi_ext":"null"}}
```

- `ts`：UTC 秒（整数），仅在 RTC 已完成授时时出现；上位机可用它对齐时间轴。
- `ms`：秒内毫秒（0~999），网关拼成 `ts + ms/1000` 存库。
- `temp`/`humi`：板载 AHT20 温湿度（℃，%RH）；`lux`：BH1750 光照（lx）；`press`：BMP280 气压（hPa）。
- 采样失败时对应字段为字符串 `"null"`，不影响其它通道。保留 `temp_ext`/`humi_ext` 字段，RS485 关闭时均为 `"null"`。

MQTT 下行每帧一个 JSON 对象，必须包含正整数 `cmd_id`（1～2147483647）和 `cmd`。以下各行单独发送：

```jsonl
{"cmd_id":21,"cmd":"led","val":1}
{"cmd_id":22,"cmd":"beep","val":1}
{"cmd_id":23,"cmd":"interval","val":5}
{"cmd_id":24,"cmd":"mem"}
```

`led` 和 `beep` 接受 0/1，蜂鸣器开启后 200ms 自动关闭。`interval` 接受 1～300 秒的整数，出厂默认值 2 秒。GUI 和下行命令共用同一设置入口。AT24C02 的 `0x40` 处沿用原 8 字节记录和校验规则，忽略旧档位字节，写失败时每隔 5 秒重试。

可按 `cmd_id` 关联回执。`executed` 表示命令已经执行；`interval` 的持久化由网络任务随后处理。无有效 ID 的命令直接丢弃。示例：

```json
{"cmd_id":23,"status":"executed","cmd":"interval","state":{"interval":5}}
```

设备上线后立即发布诊断，之后每 10 秒一条，包含版本、任务栈、堆、缓存、传感器、OTA、以太网、lwIP 和 SNTP 计数。`sync_ok` 的 -1、0、1 分别表示尚无结果、最近一轮失败、最近一轮成功。

## 网页仪表盘

日常使用 RK3568 网关。`tools/web` 是独立的本地调试工具，只在可信局域网使用。配置环境变量 `MQTT_HOST`、`MQTT_PORT`、`MQTT_USER`、`MQTT_PASS`，使用具备相应订阅和发布权限的调试账号。

```powershell
python -m pip install -r tools/web/requirements.txt
python tools/web/server.py
```

浏览器打开 `http://127.0.0.1:8000`。默认订阅 `edge/property` 和 `edge/diag`，忽略历史补传，向 `edge/cmd` 发布带 `cmd_id` 的命令。页面显示 MQTT 发布结果，设备回执见 `edge/ack`。

## 远程 OTA

优先在 RK3568 网关「固件 OTA」中上传应用 bin 并启动升级。网关负责生成命令 ID、发布 `proto:"chunk1"` 请求、启动分块服务和跟踪确认结果。API 顺序为 `PUT /api/firmware/{version}`（请求体为 bin）→ `POST /api/ota`（例如 `{"version":"v0.15"}`）→ `GET /api/firmware`。

独立调试时可在设备能访问的主机上运行下列命令，手动将工具输出的 JSON 发往 `edge/cmd`。请替换为该主机的 IPv4 地址和未使用的命令 ID，避免与网关 OTA 服务同时占用端口。

```powershell
python tools/ota_server.py --host 192.168.10.1 --port 9000 --cmd-id 100001 --file build/IoTEdgeGateway.bin
```

传输协议是 `chunk1`：每块 4096 字节，帧头包含序号/偏移/长度，帧尾为 CRC32；设备写入并回读 W25Q 后返回 ACK，网关只把 ACK 的字节数计入进度，断线最多从首个未确认块重连两次。最终 ACK 只在整包 CRC 和 READY 元数据回读成功后发送。

**OTA2 首次部署**：OTA2 元数据与 OTA1 不兼容。确认没有正在执行的升级后，用 SWD 一起烧录新版 Bootloader 和应用。之后只下发带 OTA2 确认逻辑的应用。

串口（USART1 115200）：`[OTA] ready, reboot to apply` → `[BOOT] verify stage and backup` → `[BOOT] trial boot` → `[OTA] boot confirmed`。RK 的 `send done` 只表示传输结束。

- Bootloader 回读校验旧应用备份后，依次写入并验证两份 TESTING，再擦除应用。搬运或试运行期间复位，下次启动校验并恢复旧版。恢复中断可再次恢复。备份校验失败时停止恢复，保留片内内容。
- 运行满 20 秒后，在 MQTT 在线、有 3 秒内的采样快照且诊断帧成功排入发送队列时确认。90 秒未确认时看门狗任务触发复位；网关长时间离线也可能触发回滚。试运行期间拒绝新 OTA。网页以设备 ACK 进度显示下载，以 `testing / confirmed / rolled_back` 显示启动结果。

```text
[OTA] retry seq=N         当前 TCP 会话中断，服务端会从首个未确认块重发
[OTA] chunk crc failed    当前块校验失败，设备要求服务端重发
[OTA] W25 verify fail     W25Q 写入后回读不一致，升级立即失败且不会写 READY
```

## 断网续传

- W25Q 尾部 4MB 使用 256B 定长记录，共 16384 个槽位。
- 采用 WRITING → COMMITTED 两步提交，并带 CRC 校验。
- 按上报周期缓存离线帧，实时上报与 FIFO 补传独立发送（补传最多 4 条/秒）。
- 补传收到 Mosquitto PUBACK 才标记 SENT；中断可能重发。PUBACK 只确认 broker 接收，不代表 SQLite 已落库。在线未确认的实时帧暂存 RAM，在检测到断线前突然掉电可能丢失。
- `edge/property` 补传帧增加 `replay:true`，配套网关只写历史并进入北向队列，不刷新当前值或触发实时告警。
- 上电扫描记录头恢复队列，无需单独保存读写指针。
- 缓存满时保留旧数据并丢弃新数据，同时累计 dropped 计数。

## 主机回归

在工程根目录运行，要求 Python 3 和 GCC。网络测试自动使用示例配置，无需私有头文件。

```powershell
python tools/test_eth_cache.py
python tools/test_ota_chunk1.py
```

前者覆盖 MQTT、命令、配置、缓存、诊断和 SNTP；后者覆盖分块发送、CRC 重试、异常 ACK 和中途断线。`tests/ota/test_boot.c` 可在 Linux 上按文件首行编译运行，使用内存模拟两种 Flash，覆盖状态写入中断、镜像损坏及搬运和恢复时复位。实板需另测复位、断电及串口确认。
