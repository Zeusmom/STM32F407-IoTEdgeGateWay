# STM32F407 IoT Edge Gateway

**v0.17 · 以太网固件**：[烧录与构建说明](RELEASE.md) · [STM32 固件仓库](https://github.com/Zeusmom/STM32F407-IoTEdgeGateWay) · [配套 RK3568 网关、Web 与 Qt](https://github.com/Zeusmom/RK3568-Iot-GateWay)

STM32F407ZGT6 通过 LAN8720A 直连 RK3568，使用 lwIP 实现 MQTT 上报、SNTP 授时与 TCP 分块升级。v0.17 包含任务与设备业务拆分、五页 GUI 模块化、结构化日志及加强的 OTA 首启确认。该版本已通过实板 OTA；长时稳定性测试待进行。

## 主要功能

- **多传感器采集**：AHT20（温湿度）、BMP280（气压）、BH1750（光照），500ms 采样周期。
- **本地仪表盘**：FSMC LCD、LVGL 8，包含概览、控制、报警、云端、系统五页，触摸与按键均可操作。
- **以太网通信**：订阅确认后进入在线状态，实时上报和离线补传分别等待 QoS 1 确认。云端页显示链路、服务器、主题及缓存数量。
- **时间同步**：物理链路接通后立即查询 RK3568 的 NTP 服务（`192.168.10.1:123`），失败时依次尝试备用地址。每轮结束后等待 60 秒，链路断开时释放查询资源。SNTP 等待应答期间 MQTT 继续工作。
- **断网续传**：W25Q128 尾部 4MB 环形缓存，掉电后可继续补传。
- **OTA 升级**：独立 Bootloader、W25Q 固件暂存和备份、CRC32 校验、首次启动确认和失败回滚。
- **系统保护**：FreeRTOS 任务运行监控、IWDG 独立看门狗。
- **设备控制与报警**：按键、触摸和 MQTT 共享 LED/蜂鸣器控制；温湿度报警、静音与蜂鸣测试按优先级协调。
- **任务健康检查**：传感器、GUI、按键和网络任务完成一轮工作后签到。MQTT 离线或传感器读数无效不会触发复位；持续 3 秒无进展时停止喂狗。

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

**B1 必须拨到 ON**，让 PA1 接收 RMII REF_CLK。STM32 使用 `192.168.10.2/24`，RK3568 设备侧网口使用 `192.168.10.1/24`。PA2 用于 ETH_MDIO，板载 USART2/MAX485 路径保持关闭，PG6 输出低电平。

### 外接 RS485

- MAX3485 接 3.3V、GND、PC6→DI、PC7←RO、PC2→DE、PC3→/RE。DE 和 /RE 分开接。音频扩展板和 ESP8266 保持拔除。
- USART6 9600 8N1。KTH2-R 地址 1，功能码 03 从 0x0300 读两个寄存器，温湿度单位 0.1。B-RS-L30 地址 2，从 0x0002 读两个寄存器，高字在前，除以 1000 得 lx。
- **改址前单独连接光照传感器**。参考[同型号协议第 3、5、6 页](https://www.halkdz.com/uploads/files/1792983314024-10d29b3363ec.pdf)。v0.19 配套网关网页「设备诊断」可检测、写入、验证。仅在确认隔离、只读检测通过并手动确认后向地址 1 写 `01 06 00 64 00 02 49 D4`。检测无法证明总线只有一台设备。未收到正确回显时不要自动重发。断电重启光照传感器，验证地址 2 的地址寄存器和光照数据，成功后再断电并联 KTH2-R。普通轮询不改址。
- 每 500 ms 各读一次，单次响应超时 150 ms，失败下个周期重试。`[485]` 日志错误码：1 发送、2 接收、3 超时、4 帧格式/地址、5 CRC、6 从站异常、7 越界。

## 工程结构

```text
IoTEdgeGateway/
├─ App/
│  ├─ Core/             任务表、传感器快照与定点格式化
│  ├─ Device/           设备控制与报警
│  ├─ Diagnostics/      上电自检、探针与故障处理
│  ├─ Health/           任务签到与看门狗
│  ├─ Input/            物理按键任务
│  ├─ Sensor/           传感器采样任务
│  ├─ Time/             RTC 时间服务
│  ├─ Config/           网络参数、私有配置模板、上报周期持久化
│  ├─ Network/          vNetworkTask、network_poll
│  │  └─ Ethernet/      MQTT 会话、非阻塞 SNTP、设备诊断
│  ├─ Cloud/            命令队列与 ACK、实时与补传遥测、JSON、GUI 查询接口
│  ├─ Storage/          断网缓存
│  ├─ Ota/              OTA 状态机、chunk1 传输、CRC 与元数据
│  └─ Gui/              LVGL 控制器、任务和五个页面模块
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

采集任务按 500ms 绝对节拍发布完整快照，温度、湿度以 0.1 为单位存储；GUI、报警和网络各自维护消费序号。独立控制服务仲裁按键、界面、远程命令与报警蜂鸣请求。看门狗健康门限仅判断任务是否继续推进，网络断开、单个传感器离线和 OTA 试运行期间的正常轮询不会被误判为系统卡死。

概览、控制、报警、云端和系统页面分别位于 `App/Gui/gui_page_*.c`。`gui_home.c` 负责导航、浮层和页面切换。各页独立持有控件，GUI 任务独占 LVGL 对象。

日志通过 `bsp_log` 提供 ERROR/WARN/INFO/DEBUG/TRACE 等级、固定长度静态队列和单独输出任务。队列满或 UART 发送失败会计入丢弃数，`mem` 诊断会显示该计数。HardFault 与栈溢出处理使用不依赖调度器的 UART 直接输出。默认日志等级为 INFO。

OTA 分为应用升级状态机与传输层：`app_ota.c` 管理元数据、整包 CRC、启动试运行确认及复位；`app_ota_transport.c` 独占 raw TCP `chunk1` 帧接收、分块校验、W25Q 暂存回读和 ACK。分块线格式与 RK3568 发送工具保持兼容。启动确认条件见[远程 OTA](#远程-ota)。

## 私有配置

首次使用请复制模板，已有配置请直接核对：

```powershell
if (!(Test-Path App/Config/app_secrets.h)) { Copy-Item App/Config/app_secrets.example.h App/Config/app_secrets.h }
notepad App/Config/app_secrets.h
```

填写 `EDGE_MQTT_USER`、`EDGE_MQTT_PASS`，核对 broker（默认 `192.168.10.1:1883`）和各主题。客户端 ID 固定为 `stm32-edgegw-eth`。`App/Config/app_secrets.h` 已被 `.gitignore` 忽略。不要提交私有头文件或公开含真实凭据的镜像。

## 构建

### STM32CubeIDE

导入工程根目录，选择 Debug 或 Release 构建应用。Bootloader 使用独立脚本。当前 `IoTEdgeGateway.ioc` 未完整描述手工维护的以太网配置。用 CubeMX 重新生成前请备份工程，启用 **Keep User Code when re-generating**，并核对生成后的 RMII、lwIP、`.cproject` 和中断配置。`python tools/check_cubemx_config.py` 可检查关键 GPIO、外设初始化和两套构建的源码/include 路径；RMII/LwIP 仍需人工检查。

### 命令行编译（Windows）

```bat
build.bat          REM 仅编译，生成 build\IoTEdgeGateway.elf / .hex / .bin
flash.bat          REM 若产物缺失则先编译，再通过 ST-LINK 烧录应用
```

构建前把 `App/Config/app_config.h` 中的 `APP_FW_VERSION` 更新为目标版本。`build.bat` 会清理并重建 `build/`，其中 `build/IoTEdgeGateway.bin` 可用于 OTA。该目录不纳入 Git。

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
- 采样失败时对应字段为字符串 `"null"`，不影响其它通道。外部温湿度为 `temp_ext`/`humi_ext`，外部光照 `lux_ext` 单位 lx，保留三位小数。`lux` 和光照报警仍使用 BH1750。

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
- 启动确认要求试运行至少 20 秒、关键任务健康、3 秒内的快照至少有一个板载通道有效、当前 MQTT 会话收到实时上报的 QoS1 PUBACK，且诊断帧成功排入发送队列。补传的 PUBACK 不计入。
- 联网试运行期间，首个实时 PUBACK 前，空闲时的上报间隔临时限制为最多 5 秒，原保存周期不变。90 秒未确认时看门狗任务触发复位；网关长时间离线或所有板载传感器持续无效都可能触发回滚。试运行期间拒绝新 OTA。网页以设备 ACK 进度显示下载，以 `testing / confirmed / rolled_back` 显示启动结果。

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

在工程根目录运行，要求 Python 3 和主机 GCC。`test_eth_cache.py` 使用示例配置，覆盖网络、设备和日志；其中 `test_log.c` 模拟 FreeRTOS 队列和 UART，验证启动输出、等级过滤、FIFO、队列满、发送失败计数及长行截断。运行整体验证脚本还需配置应用头文件及 ARM 工具链。

```powershell
python tools/check_cubemx_config.py
python tools/test_eth_cache.py
python tools/test_ota_chunk1.py
powershell -NoProfile -ExecutionPolicy Bypass -File tools/verify_build.ps1 -GccPath $env:GCC_PATH
```

`check_cubemx_config.py` 检查 `.ioc` 引脚与 `main.h` 宏、初始化顺序、RTC/LSE、手工中断入口，以及 GCC/Debug/Release 的 C include 路径；RMII/LwIP 由手工维护，检查器会提示重新生成后复核。`verify_build.ps1` 汇总 GCC、Bootloader 和主机回归。`test_ota_transport.c` 在主机端模拟 TCP/W25Q，测试实际 OTA 接收及状态代码，覆盖拆包、重传、重复块、CRC 拒绝、READY 写入失败、确认门槛和确认超时；`test_ota_chunk1.py` 覆盖 RK 发送端的 CRC 重试和断线续传。`tests/ota/test_boot.c` 使用内存模拟两种 Flash，覆盖状态写入中断、镜像损坏及搬运和恢复时复位。主机测试不替代实板断电和长稳验证。
