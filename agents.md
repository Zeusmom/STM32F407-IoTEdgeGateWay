# IoTEdgeGateway 推进日志

> 项目：启明欣欣 STM32F407ZGT6（高配版 V6.1）物联网边缘网关
> 工具链：STM32CubeMX 6.18.1 + STM32CubeIDE 2.2.0 + FreeRTOS V11.1.0（手动集成）
> 协作方式：AI 给 CubeMX 配置清单 → 用户手动配置并确认 → AI 写代码并验证编译
> 规划依据：`D:\STM32F407ZGT6\` 三份方案文档（18 步路线图）

---

## 状态总览

| 阶段 | 内容 | 状态 |
|---|---|---|
| M0 | 时钟 168MHz / LED / 按键 / 蜂鸣器 | ✅ 板验通过 |
| M0+ | FreeRTOS V11.1.0 手动集成（heap_4 32KB / TIM6 HAL 时基 / 间接路由） | ✅ 板验通过 |
| Step1 | TIM7 1ms 中断（Prescaler=83 / Period=999 / NVIC 5） | ✅ 板验通过 |
| Step2 | BSP/bsp_gpio 封装 + key_scan + 按键任务 | ✅ 板验通过 |
| Step3 | USART1 115200 日志（bsp_uart：__io_putchar / log_printf / Banner / 心跳） | ✅ 板验通过（3 分钟连续运行） |
| Step4 | BSP/bsp_dht11（单总线 + DWT us 延时）+ vSensorTask | ✅ 板验通过（真机数据脚 PA15，见 Step4 补） |
| Step5 | RS485 驱动（USART2 + PG6 方向控制） | ⏸ 挂起，等硬件（P15 跳线帽、485 模块/传感器） |
| Step6 | Modbus RTU 主站 | ⏸ 挂起，等 RS485 温湿度传感器 |
| Step7 | W25Q128（SPI1）+ AT24C02（软件 I2C） | ✅ 板验通过（两项 PASS） |
| Step8 | FSMC + LCD 点亮（ILI9341） | ✅ 板验通过（MADCTL 修复后四色铺满、彩条正常） |
| Step9 | 触摸 XPT2046（软件 SPI + 五点校准） | ✅ 板验通过（校准参数存 EEPROM，坐标正常） |
| Step10 | 外部 SRAM 1MB（FSMC NE3 @0x68000000） | ✅ 板验通过（1MB 走马灯 3 轮 PASS） |
| **Step11** | **LVGL 8.3.11 移植（显示/输入端口 + 首个界面）** | ✅ 板验通过（界面+左下 PING 点击计数正常）；**已知硬件限制：触摸屏 X 中央区故障，UI 按钮靠边布局** |
| **Step12** | **任务骨架（sensor→发布/订阅→GUI 本地闭环）** | ✅ 板验通过；真实 DHT11 已于 Step4 补接入（`SENSOR_SIMULATE=0`） |
| **Step15** | **cJSON 封包（OneNET 物模型 JSON）** | ✅ 板验通过（串口 2s 一条合法 JSON+回读自检）；payload 三通道共用 |
| **StepE** | **以太网上行（LAN8720+LwIP raw UDP→电脑）** | ✅ 板验通过（PC 自制 UDP 脚本每 2s 收 JSON from 192.168.0.10） |
| **Step15b** | **MQTT 客户端骨架（LwIP mqtt.c→PC mosquitto）** | ✅ 板验通过（上行 post 2s 一条进 broker、下行 set 命令板子串口回显）；Step13 接 OneNET 只改 app_mqtt.c 顶部宏 |
| **Step4 补** | **DHT11 真机接入** | ✅ 板验通过：P8/P9 均为母座且引脚序不合 → 改用 P12 排针 PA15（Label `DHT11_TEMP`）+ 杜邦线，`SENSOR_SIMULATE=0` |
| **Step13-MN316** | **NB-IoT 上云（AT 状态机 + 欣旭云 MQTT）** | ⏸ **挂起（未板验完成，代码存 `wip/mn316-att` 分支）**：网络段 AT→CSQ 全通，MQTT_CONN 未验证通过 |
| **Step14-ESP8266** | **WiFi 上云（USART6 + AT + 手搓 MQTT + 巴法云）** | ✅ 板验通过：本机 mosquitto 与 **巴法云 `mqtt.bemfa.com:9501`** 均打通；主题 `DEMOTEST` 上行 `/up`、下行 `/set`；GUI 绿色显示 `cloud: mqtt.bemfa.com`；10s 上报（免费版约 10 条/分钟） |
| **Step14c-远程控制** | **巴法云下行命令解析** | ✅ 板验通过：`led`/`beep`/`interval` + 纯文本 `on/off`；修复 payload 未跳过主题、兼容控制台 `"{""cmd"":...}"` 转义格式 |
| **Step16-断网续传** | **W25Q128 环形缓存（CRC + 两步提交 + 补传）** | ✅ 板验通过：离线按 10s 缓存、重连 FIFO 补传、掉电后 pending 保留；4MB/16384 条，满时丢新保旧 |
| **Step17-IWDG** | **独立看门狗（寄存器实现）** | ✅ 板验通过（稳定运行不复位）：PR=4/RLR=4000≈8s，`wdg` 任务 1s 喂狗；未做“强制挂死→复位”反向验证 |
| **Step17-OTA(阶段1)** | **Bootloader 分区与跳转** | ✅ 板验通过：Bootloader@0x08000000/64KB，Application@0x08010000/960KB；非法向量停在 Bootloader，合法向量跳转应用 |
| **Step17-OTA(阶段2)** | **OTA 下载 + W25Q 暂存 + Bootloader 搬运** | ✅ 正常路径板验通过：巴法云下发 ota 命令，TCP 9000 下载 341012B/CRC 0x9DEA14F1；Bootloader 校验、擦 S4~S11、搬运、回读、DONE 后跳转，应用重新在线；失败场景 F1 待重测、F2 通过、F3~F5 等待 |
| **Web-Dashboard** | **本地网页仪表盘（后续可部署云服务器）** | 📋 需求已记录、暂缓实施；采用本地 MQTT 桥接服务 + WebSocket + 浏览器，先验证巴法云多客户端是否互踢 |
| **Step19-US** | **超声波独立定时器方案（TIM2_CH3）** | ✅ 代码完成并板验正常：循迹已移除；TRIG=PB11、ECHO=PB10/TIM2_CH3，加入超时恢复并解耦 DHT11 有效性 |
| **Step20-ThirdParty** | **第三方库迁出 CubeMX 管理目录** | ✅ LVGL/cJSON 已迁至 ThirdParty，IDE/GCC 路径同步，BUILD OK，体积不变 |
| **Step21-MemFix** | **mem 命令遵守 LVGL 单任务边界** | ✅ FreeRTOS 信息仍由命令调用者输出，LVGL 堆诊断改由 GUI 任务执行；BUILD OK，待板验 |

架构现状：
- `BSP/`：bsp_gpio、bsp_uart、bsp_dht11、bsp_spi1_w25q、bsp_i2c_at24c02、bsp_lcd、bsp_touch、bsp_sram
- `Middlewares/`：FreeRTOS（手动集成）、LVGL（8.3.11，内核堆 64KB 已挪 CCM）、cJSON（v1.7.19）；LwIP 已随以太网通道移除
- `LWIP/`：已删除（以太网 StepE/15b 代码保留在 git 历史；`app_udp.c`/`app_mqtt.c` 用 `#if APP_NET_ETH` 留档）
- `BSP/` 新增 `bsp_esp8266`（USART6 单字节中断 + 1024B 环形缓冲 + AT/+IPD 分帧 + CIPSEND）
- `App/`：app_tasks（key/sensor/cloud 512/512/1024字 prio2 + gui 2048字 prio1）+ app_msg + app_pack + app_cloud（WiFi 上云状态机）+ gui_home（含 cloud 状态行）
- `main.c`：TIM7 回调里 g_tim7_1ms++ + app_lvgl_tick_1ms()（lv_tick_inc(1)）
- 已知踩坑：任务栈 128 字装不下 log_printf（vsnprintf+缓冲）→ 栈溢出静默失效；已改 512 字 + `configCHECK_FOR_STACK_OVERFLOW=2` + 溢出钩子

---

## 详细日志

### 2026-12-06 上午（M0~Step1）
- 确认工程基座：.ioc 时钟 HSE 8MHz→PLL→168MHz、SWD、TIM6 时基
- CubeMX CLI 激活 TIM7（1ms），生成 `MX_TIM7_Init`/`TIM7_IRQHandler`，NVIC 优先级 5
- `main.c`：`HAL_TIM_Base_Start_IT(&htim7)`，回调 `g_tim7_1ms++`（预留改 `lv_tick_inc(1)`）
- GCC 脚本（.codebuddy/build.ps1）验证编译通过

### 2026-12-06 下午（Step2~3）
- Step2：新建 BSP/bsp_gpio（LED/KEY/BEEP 宏 + 10ms 消抖 key_scan），vKeyTask 验证按键翻转
- Step3：CubeMX 配 USART1（PA9/PA10 115200，NVIC 5）→ 新建 BSP/bsp_uart（__io_putchar、log_printf 整包发送、log_banner）
- 板验问题排查：Banner 后日志无声但 LED 正常 → 定位为任务栈溢出（128 字太小）→ 栈加到 512 字 + 溢出钩子，3 分钟连续运行验证通过
- 任务重构：按用户建议新建 App/app_tasks，任务代码从 main.c 迁出，任务表集中管理

### 2026-12-06（Step4）
- CubeMX 配 PD3（GPIO_Output + Pull-up + 默认 High + Label DHT11）
- 新建 BSP/bsp_dht11：DWT 微秒延时、MODER 运行时切换、40bit 读取（高电平时长判位）、全超时保护
- vSensorTask 每 2s 采样打印温湿度；GCC 编译通过
- ⏳ 板验挂起：DHT11 未到货

### 2026-12-06（Step7 启动）
- Step5/6 挂起（等硬件），转入 Step7：W25Q128 + AT24C02
- 用户完成 CubeMX 配置：SPI1 Full-Duplex Master（Mode0，Prescaler=8 → 10.5MHz，软 NSS）、PG8=W25_CS、PB8/PB9 开漏+上拉=IIC_SCL/SDA
- 新建 BSP/bsp_spi1_w25q：JEDEC ID（EF4018 校验）、任意长度读、自动跨页编程、4KB 扇区擦除、BUSY 忙等待（超时保护）
- 新建 BSP/bsp_i2c_at24c02：软件 I2C 100kHz（DWT 延时）、页写自动拆分 + ACK 轮询替代固定 5ms 延时、任意长度读
- vSensorTask 增加一次性 storage_selftest()（W25 64B 擦写读比对 @sector0 + AT24C02 8B 写读比对 @0x00）
- 编译通过（Flash 24.1KB / RAM 36.9KB）
- 遗留小项：PG8 在 CubeMX 中默认电平为 Low（上电即选中 Flash、LED2 常亮），建议改为 High；代码已在 w25_init() 兜底拉高
- ✅ 板验通过（W25/AT24 两项 PASS，心跳与 tim7_tick 严格同步；DHT11 未到货报 no response 属预期）

### 2026-12-06（Step8：FSMC + LCD）
- 用户完成 CubeMX 配置：FSMC Mode = NOR Flash/PSRAM/SRAM/ROM/LCD **4**（=NE4），Memory type = LCD Interface，Register Select = A12(PG2)，Data 16bits，Write Operation Enabled，Extended Mode Disabled，ADDSET=0 / DATAST=10 / BusTurnAround=0；PF10 = LCD_BL（默认 Low）
- CubeMX LCD 异步模式下 Address / Asynchronous Wait / CLKDivision / DataLatency 不显示，属正常
- 生成代码核对：PE3/PE4 仍是 LED0/LED1 的 GPIO_Output（截图里 A19/A20 冲突提示为泛化告警，无实际冲突），PG2=FSMC_A12、PG12=NE4、PD4=NOE、PD5=NWE、D0~D15 全对；`hsram4`=Bank4，HAL_SRAM_MODULE_ENABLED 已开
- 新建 BSP/bsp_lcd.c/.h：命令/数据地址 0x6C001FFE / 0x6C002000、ILI9341 表驱动初始化序列（0xD3 读 ID 时临时放慢 FSMC DATAST 再恢复）、读 ID / 窗口 / 画点 / 填充 / 清屏 / 背光 PF10
- App/app_tasks.c 新增 vDisplayTask（读 ID + 红绿蓝白各 1s + 彩色条定格，跑完 vTaskDelete(NULL)），已登记任务表
- 编译通过（Flash 26.2KB / RAM 36.9KB）
- 首轮板验：ID=0x9341 正确、四色刷屏正常，但**屏幕底部（软排线朝上侧）约 1/5 出现黑白条纹/花屏**
- 依据用户提供的《2.8寸ILI9341 TFTLCD尺寸图（钢化玻璃TP）.pdf》定位：面板原生 **240(RGB)×320 竖屏**，而 `bsp_lcd.c` 初始化表把 MADCTL(0x36) 写成 `0x48`（MV=0，未交换行列），导致按横屏 320×240 写入时行 240~319 共 80 行从未刷新、列地址 240~319 被丢弃 → 底部花屏/渐变不全
- 修复：新增 `bsp_lcd.h` 的 `LCD_MADCTL_LANDSCAPE` 宏（默认 `0x28`：MV=1 横屏 320×240 + BGR=1），注释列出 0x68/0x88/0xE8 镜像旋转候选与 RED/BLUE 互换时改 `0x20` 的说明；初始化表引用该宏
- 编译通过（Flash 26.2KB），⏳ 待用户重新烧录复验：四色应铺满全屏、定格彩条应上下各半且无条纹
- 复验通过：彩条渐变沿长边 320 变化、上下各半沿短边 240 对切，无条纹 → MADCTL 修复确认生效

### 2026-12-06（Step9：触摸 XPT2046）
- 用户完成 CubeMX 配置并生成：PA5=T_CLK、PB0=T_CS、PB1=T_MOSI、PB2=T_MISO、PF11=T_PEN（五组宏确认无误），NVIC 未勾（轮询）
- 新建 BSP/bsp_touch.c/.h：软件 SPI（CS 低→8bit 命令上升沿锁存→1 BUSY 周期→12bit 下降沿读）、0x90 读 X / 0xD0 读 Y、8 次采样去抖（抖动 >120 丢弃整批）
- 五点校准（四角+中心）：最小二乘拟合 x=ax*adx+bx*ady+cx / y=ay*adx+by*ady+cy（3x3 正规方程高斯消元），参数（magic+6 float+CRC16=30B）存 AT24C02 @0x20（避开 0x00~0x07 自检区），存入后读回校验
- vTouchTask：延后 5s 启动（等显示自检跑完）→ touch_init（无参数或开机按住 KEY0 强制重校准）→ 50ms 轮询 T_PEN 打印 [TOUCH] x=..,y=..，一次按压一行
- 编译通过（Flash 28.9KB / RAM 36.9KB）
- ⏳ 板验挂起：首次上电应自动进五点校准（依次左上→右上→左下→右下→中心，屏上黄十字），完成后触摸打印坐标

### 2026-12-06（小任务：串口日志降噪）
- 用户反馈串口输出杂乱不便调试：心跳每 1s 一条 + DHT11 no response 每 2s 一条持续刷屏
- bsp_uart：log_printf 增加秒级时间戳前缀 `[   42] `（`LOG_TIMESTAMP_ENABLE` 开关，默认开）
- App/app_tasks.c 顶部新增集中日志策略块：`LOG_HEARTBEAT_SEC=10`（0=关）、`LOG_DHT11_SAME_SEC=30`（状态/数值变化立即打印，相同结果按间隔提醒）、`LOG_TOUCH_ECHO`（触摸回显开关）
- 编译通过（Flash 29.2KB）

### 2026-12-06（Step9 板验 + Step10：外部 SRAM）
- Step9 板验通过：首次上电自动五点校准并提示 `calibration saved to EEPROM`，复位后 `calib loaded`，触摸坐标随手指移动；彩条 vs 黑屏定格差异解释（有无校准参数决定是否进校准清屏）
- 用户完成 CubeMX：FSMC 再勾 `LCD 3`（NE3=PG10）、Memory type=SRAM、Address 19bits、Data 16bits、ADDSET=1/DATAST=10/BTA=0；地址线 A0~A5=PF0~5、A6~A9=PF12~15、A10/11=PG0/1、A12=PG2(与 LCD RS 共享)、A13~15=PG3~5、A16~18=PD11~13、NBL0/NBL1=PE0/PE1
- **发现问题**：`hsram3.Init.WriteOperation = DISABLE`（用户漏勾 Write Operation），SRAM 只读，需用户回 CubeMX 开 Enabled 后重新生成；Bank4/LCD 配置原封未动 ✅
- 新建 BSP/bsp_sram.c/.h：SRAM_BASE_ADDR=0x68000000 / SRAM_SIZE=1MB；走马灯自检 3 轮全 1MB（0x55AA 棋盘 / 0xAA55 互补 / 地址敏感 i*2+1），失败返回首个失配地址，~1.2s 一次性
- vSensorTask 在存储自检后执行 SRAM 自检，打印 `[SRAM] 1MB walk test PASS/FAIL @addr`
- 编译通过（Flash 29.6KB / RAM 37.0KB）
- ⏳ 板验挂起：等用户改完 Write Operation 烧录，看 `[SRAM] 1MB walk test PASS`
- ✅ 板验通过：`[SRAM] 1MB walk test PASS (0x68000000~0x680FFFFF)`（用户已改 Write Operation=Enabled）

### 2026-12-06（Step11：LVGL 8.3.11 移植）
- 版本决策：按规划文档用 8.3.11 而非 9.x（Cortex-M4F 无 NEON 拿不到 9.x SIMD 渲染收益；ThorVG 矢量引擎 Flash 占用大涨；8.3 是 8.x 收官版资料最全；差异封在 port 层可随时升级）
- 用户放置源码：Middlewares/LVGL/{src, lvgl.h, LICENCE.txt}（376 文件与官方一致；lvgl.h 最初放错在 Middlewares 根，已移到 LVGL/ 下与 src 同级）
- 新建 `Middlewares/LVGL/lv_conf.h`：RGB565 / LV_COLOR_16_SWAP=0（FSMC 整字传输）/ LV_MEM_CUSTOM=1 重定向外部 SRAM / LV_USE_PERF_MONITOR=1（验证期 FPS 角标）/ 字体只开 Montserrat 14+20 / Demos 全关
- 新建 `Middlewares/LVGL/lv_mem_sram.c/.h`：LVGL 内核堆 first-fit 分配器，64KB @SRAM 0x68010000，块头 8B+相邻空闲合并+realloc；LVGL 单任务访问不加锁
- `BSP/bsp_lcd` 加 `lcd_blit()`（设窗后整块写，LVGL flush 用）；`BSP/bsp_touch` 加 `touch_read_fast()`（单次采样 ~0.5ms，不阻塞 GUI）
- 新建 `Middlewares/LVGL/lv_port_disp.c/.h`：lv_init 在此调用；双缓冲 320x40 x2 @SRAM 0x68000000/0x68006400；flush → lcd_blit
- 新建 `Middlewares/LVGL/lv_port_indev.c/.h`：POINTER 设备，read_cb 走 touch_read_fast；touch_init 在此调用（参数无效自动校准）
- `main.c` TIM7 回调加 `app_lvgl_tick_1ms()`（lv_tick_inc(1)），`app_tasks.h` 声明
- `App/app_tasks.c`：删除 vDisplayTask/vTouchTask，新增 vGuiTask（lcd_init → lv_port_disp → lv_port_indev → gui_home_show → 5ms lv_timer_handler 循环，8KB 栈最低优先级）
- 新建 `App/gui_home.c/.h`：首屏（标题 + 占位温湿度 + PING 按钮点击计数），留 `gui_home_update_sensor()` 接口给 Step12 采集接入
- build.ps1 纳入 LVGL src（递归）+ 根层 port 文件 + include path
- 编译通过：Flash 236KB / RAM 38KB（LVGL 内核增量 ~207KB，1MB Flash 占 23%）
- 适配小坑：8.3.11 indev read_cb 返回 void、字段名 continue_reading
- ⏳ 板验挂起：用户在 CubeIDE 把 src 设 source folder + include path 加 Middlewares/LVGL 后编译烧录，屏幕应出现深色界面 + FPS 角标，触摸 PING 按钮计数
- CubeIDE 编译报错修复：lv_conf.h 的默认相对查找（../../lv_conf.h）在 CubeIDE make 构建下失效 + include path 未加 → 指引用户 Properties→Paths and Symbols：①Includes(GNU C) 加 /IoTEdgeGateway/Middlewares/LVGL ②Symbols(GNU C) 加宏 LV_CONF_INCLUDE_SIMPLE ③Source Location 标签页加 /IoTEdgeGateway/Middlewares/LVGL 整个文件夹（该版本无 Add/Remove from Build Path 选项，Source Location 等效）；编译烧录后屏幕灰、无心跳、[GUI] started 未打印
- **HardFault 定位（时序竞争）**：vSensorTask 的 1MB 走马灯自检会重写全部 SRAM（含 LVGL 堆 0x68010000 的分配器链表与已分配对象），与 vGuiTask 的 LVGL 初始化并行 → 堆被毁 → lv_sram_malloc 越界 → HardFault（证据：[GUI] started 与心跳都没出现，SRAM 测试与 touch_init 时间戳重叠）
- 修复：新增 volatile 标志 g_sram_test_done，vSensorTask 自检结束置位、vGuiTask 开头等待（20ms 轮询）；lv_mem_sram.c 加 blk_sane() 链表边界防御（size 越界即拒绝遍历，防静默踩踏）
- 编译通过（Flash 236KB），⏳ 板验挂起：等待标志生效后屏幕应出深色界面+FPS 角标+PING 计数
- **HardFault 第二轮定位（决定性手段）**：HardFault_Handler 加寄存器转储（MSP/PSP 判别取栈帧，打印 PC/LR/CFSR/HFSR/BFAR，USER CODE 段内实现 fault_dump，PC 可用 addr2line 对 .elf 反查）；结果 PC=draw_bg_img(lv_draw_sw_rect.c:358)、BFAR=0x0FF30FF7（形如两个 12bit ADC 值拼合）→ LVGL 内部结构被污染 → 元凶判定为自写 lv_sram 分配器在 malloc/free/realloc 循环后块链不一致
- **A/B 实验定案**：lv_conf.h 改 LV_MEM_CUSTOM=0 + LV_MEM_SIZE=64KB（LVGL 内置分配器，静态数组放内部 RAM），烧录后界面正常显示 → 自写分配器方案废弃；lv_mem_sram.c 留存不用（blk_sane/free 短路顺序 bug 已修作教训）。架构定案：内核堆 64KB 内部 RAM，外部 SRAM 只放 LVGL 绘制缓冲（51KB）+ 未来大报文池。内部 RAM 静态占用 38→104KB（128KB 内，CCM 64KB 空闲）
- Step11 板验（A/B 版）：界面显示正常 ✅；**发现左右镜像**（手机拍照镜像回来即正）→ MADCTL 0x28→0x68（MV=1+MX=1+BGR=1）
- **触摸"无反应"根因 = 镜像 + touch_read_fast 无 dummy read**：镜像使按钮像素坐标与按压物理位置错位；XPT2046 是滞后型器件（发命令读到上一次转换结果），原 8 次交错采样靠平均掩盖，单次采样直接拿到错通道脏数据 → touch_read_fast 加 dummy read（X/Y 各先丢一次）
- ping_event_cb 加串口日志 [GUI] PING clicked (#n)（替代已删除的 vTouchTask 坐标回显；触摸无 [TOUCH] 打印属预期）
- **注意：MADCTL 改动后 EEPROM 旧校准参数作废，必须按住 KEY0 复位强制重校准**
- DHT11 未接：gui_home_update_sensor() 接口就绪，温湿度上屏验证挂起至硬件到货（Step12 一并做本地闭环）
- 编译通过（Flash 238KB / 内部 RAM 104KB），⏳ 复验挂起：镜像消失 + KEY0 重校准 + PING 点击计数/串口日志
- 复验反馈：镜像已解决 ✅；触摸仍无反应——日志 [TOUCH] calib loaded 显示加载的是镜像前旧参数，用户无法做"按住 KEY0+复位"（五向按键只能点按）
- 方案改进：CAL_MAGIC 改为 (0xCA1BF00D ^ LCD_MADCTL_LANDSCAPE)——校准参数与显示方向绑定，MADCTL 改动后旧参数 magic 不匹配自动失效、开机自动重校准，不再依赖按键；KEY0 强制校准仍保留备用
- 按用户要求清理：gui_home ping_event_cb 删串口日志（屏幕计数即反馈）；vGuiTask 四步启动插桩改 GUI_BOOT_LOG 开关默认 0
- 编译通过（Flash 238KB），⏳ 复验挂起：烧录即自动重校准 → 校准后 PING 计数正常即 Step11 完结
- 复验反馈：magic 绑定生效（开机自动进校准）✅，但出现两个新线索：开机纯黑屏、点一下才出十字；校准保存后复位仍进校准
- **校准流程两 bug 修复**：①touch_calibrate 循环只画"下一个"十字，第一个十字从未绘制 → 开机黑屏、用户乱点的位置被当作左上校准点 → 拟合必错 → 触摸乱；改为循环开头先画当前十字 ②cal_wait_release 3s 超时即中断未保存（日志却照打 saved 误导）→ 中断原因日志（release/press timeout）+ cal_save 失败细分日志（eeprom write/read error、verify mismatch）
- 编译通过（Flash 238KB），⏳ 复验挂起：开机应显示左上十字 → 按点校准（每点松手要快，3s 内）→ 校准后 PING 计数
- 复验反馈：直接进主页面无校准画面 → 上一轮（Bug A 时代）保存的坏数据 magic 匹配被加载（第一点乱点 → 映射坏 → 触摸无效）；CAL_MAGIC_BASE 递增 0xCA1BF00E（v2）作废坏数据触发一次重校准，此后固定
- **触摸无效真因（数据级证据）**：日志 5 点 adc 中前 4 点线性自洽（X 正向 780↔2860、Y 反向 2900↔1100），第 5 点 center adc=(3666,56) 完全离群（浮空值特征，按压中途抬手，垃圾读数进均值）→ 5 点最小二乘被离群点污染 → 映射整体崩坏 → PING 点不中。**校准流程本身没问题，是数据质量防线缺失**
- **三层质量防线**：①touch_read_raw 重构——浮空检测（按压状态+ADC ∈[50,4050]）丢弃重采、多采 4 个候选、剔除 min/max 各一个再平均 ②拟合后自检——反算 5 个校准点屏幕坐标，任一点误差 >40px 判定离群，拒绝保存并提示 redo ③CAL_MAGIC_BASE 递增 0xCA1BF00F（v3）作废含离群点的坏数据
- 编译通过（Flash 239KB 无警告），⏳ 复验挂起：重校准（这次 5 点 adc 都应线性自洽 + 无 quality poor 告警）→ PING 计数 → 复位 calib loaded
- 复验反馈：逐点几何检查生效，但中心点反复重按读数高度稳定 (3500~3800, 3400~3900)（±150 非噪声）→ 四角线性外推中心应≈(1890,1870)，实测换算物理位置≈显示区右上角外 80px（触摸膜边缘区）→ **判定硬件问题：触摸屏中心区域物理读数异常**（局部缺陷），软件不可修
- **方案：改四角校准**——仿射映射 6 参数，4 角过定最小二乘足够（cal_fit 点数参数化）；移除中心点环节；cal_point_sane 适配 4 角单调性；拟合自检 4 点反算误差 ≤40px
- **硬件疑点（待后续观察）**：触摸屏中心区域 ADC 稳定偏离线性。PING 按钮在底部中央（非正中心），校准完成后验证；若后续 UI 需覆盖正中心区域，注意中心触摸可能偏移
- 编译通过（Flash 239KB），⏳ 复验挂起：四点校准 → saved → PING 计数 → 复位 calib loaded
- **触摸无反应总根因（用户溯源要求后发现）**：lv_port_indev.c 的 indev_read 把 touch_read_fast 的 **ADC 原始值（700~3000）直接当屏幕像素坐标**喂给 LVGL（LVGL 要求 0~320），永远超屏 → 无论校准数据多正确 PING 必点不中。Step9 正常是因为 vTouchTask 用 touch_read（含校准映射）——用户"移植后触摸不适配"的直觉完全正确
- 修复：indev_read 改用 touch_read（8 次滤波 + 校准映射，输出屏幕像素坐标）；touch_read_fast 仅诊断保留
- 此前几轮校准修复（Bug A 第一十字、离群点防线、四点校准）都是必要的（保证映射正确），但最终点击不命中的一直是这个坐标量纲 bug
- 编译通过（Flash 239KB），⏳ 复验挂起：四角校准 → PING 点击计数
- **按压不稳修复**：XPT2046 的 PENIRQ 在转换期间会暂时释放——touch_read_raw 采样循环内查 PEN 会把正常按压误判抬手（press/release 每秒交替多次，LVGL clicked 永不触发）；去除循环内 PEN 检查（保留入口检查+ADC 范围过滤）+ indev 释放去抖（连续 3 次失败才算松开）
- **硬件故障实锤（X 电阻层中央区）**：全部按压记录按物理 X 排列——边缘（左上 840~952/右上 2909/左下 873/右下 2953）全部正常；中央区（中心十字 3666~3932、PING 底部中央 3624~3648）adc_x 全部飙出四角量程 → 位置相关系统性偏移=触摸屏 X 电阻层中央区域局部故障，软件不可修。尺寸图（TP AA 60x46mm > LCD 57.6x43.2mm）证实触摸比显示区大 4~6%（校准已吸收），坐标系无错误
- PING 按钮移至左下角（LV_ALIGN_BOTTOM_LEFT,16,-16）验证边缘区可点；UI 规划避开屏幕 X 中央区域，后续可考虑换触摸膜/屏总成
- ✅ **板验通过：左下 PING 点击计数正常，Step11 完结**
- 收尾清理：indev_read 诊断日志（press/adc 打印）与 cal_load 系数打印移除，保留全部修复（touch_read 映射、释放去抖、采样过滤）；编译通过（Flash 240KB）
- **Step11 软件修复总账**：①分配器换 LVGL 内置（自写 SRAM 分配器踩踏弃用）②MADCTL 0x68 修镜像 ③indev 坐标量纲（touch_read_fast ADC→touch_read 映射）④PENIRQ 转换期暂时释放→采样循环去 PEN 检查+释放去抖 ⑤校准第一十字未画修复+离群点防线+四点校准 ⑥硬件故障（X 中央区）实锤非软件问题

### 2026-12-07（Step12：任务骨架 + 本地闭环）
- 定位：sensor 与 gui 两任务此前零数据通路（gui_home_update_sensor 从未被调用，屏显 `--.-` 占位）——本步补齐"采集→队列→上屏"骨架，并为上云预留统一结构
- 新建 `App/app_msg.h/.c`：`sensor_msg_t`（seq/tick_ms/valid/温湿度整数+小数，全整数设计规避 `_printf_float`）+ xQueueSensor 深度 4 集中创建（app_msg_init），任务经 app_sensor_queue() 取句柄
- `app_tasks.c`：vSensorTask 加 `SENSOR_SIMULATE` 开关（默认 1，app_tasks.c:43）：模拟 60s 循环缓变 25.0~27.9C / 50~59%RH；xQueueSend 非阻塞、满则丢最旧+计数告警；vGuiTask 非阻塞 xQueueReceive 排空留最新、**值变化才调** gui_home_update_sensor（lv_label 无去重，避免无效重绘）；app_tasks_create() 先 app_msg_init() 再建任务
- ✅ **板验通过：屏幕温湿度 2s 缓变正常（模拟数据）**
- **DHT11 真机接入流程（硬件到货后）**：接线 DATA→PD3（裸传感器需 4.7~10K 上拉，PD3 已配内部上拉）→ `SENSOR_SIMULATE` 改 0 重编译 → Step4 一并闭环

### 2026-12-07（Step15：cJSON 封包）
- 用户确认 RJ45 方案：板载 LAN8720A(U8)+RJ45(J5)，RMII，nRST=PE2，B1 拨码决定 PA1 归属（REF_CLK ↔ ESP8266 RX 互斥）。B1 本来就 ON ✅；PA2 MDIO 与 485_TX 同节点（将来 Step5/6 启用时错峰）；Cat6 向下兼容 10/100M 可用
- 用户放置 cJSON v1.7.19（Middlewares/cJSON/）；IDE 红色报错属索引假告警
- 新建 `App/app_pack.h/.c`：app_pack_sensor_json() → `{"id":"<seq>","params":{"temp":"25.5","humi":"56.0"}}`（OneNET 物模型风格）；cJSON 钩子挂 FreeRTOS 堆（**cJSON_InitHooks**，pvPortMalloc/vPortFree）；数值字符串承载规避 %g 浮点 printf；app_pack_validate() 回读自检
- ✅ **板验通过：串口每 2s 一条合法 JSON，与屏显一致，心跳稳定**

### 2026-12-07（StepE：以太网上行 LAN8720+LwIP→电脑）
- CubeMX（用户配）：ETH RMII+NVIC5、PE2=ETH_RESET、LwIP(DHCP关/静态 192.168.0.10/24、MEM_SIZE=4096、Driver_PHY=LAN8742)；TX 三脚默认误分 PB11/12/13，改回板级真实 PG11/PG13/PG14
- 生成：LWIP/App+Target、Middlewares/Third_Party/LwIP、Drivers/BSP/Components/lan8742；NO_SYS=1 raw API
- **内存收紧**：①lwipopts.h USER CODE：PBUF_POOL_SIZE=4(默认16≈25KB)/BUFSIZE=1500/LWIP_TCP=0 ②ethernetif.c `ETH_RX_BUFFER_CNT` 12→4（模板默认 12≈18.8KB RX 池；**不在 USER CODE 区，重生成覆盖回 12 必须重改**）③PHY_PRE_CONFIG 显式 LAN8742.DevAddr=0x00（PHYAD0 接地；链路不通改 0x01）
- 新建 App/app_udp.h/.c：vNetTask（512字 prio2）10ms 调 MX_LWIP_Process() + 队列取最新→JSON→udp_sendto 192.168.0.1:8080；首包 ARP 解析延迟属正常
- **LVGL 64KB 内核堆挪 CCM**（lv_conf.h：LV_ATTRIBUTE_LARGE_RAM_ARRAY=section(".ccmram")，只修饰 lv_mem.c work_mem_int；纯 CPU 访问零 DMA，CCM 限制不影响）：主 SRAM 94%→**45%**
- 编译通过：**Flash 284.7KB(+.ccmram 64KB 计入共 351KB)/1MB；主 SRAM bss+data 57.9KB/128KB（45%）；CCM 64KB 满载**
- CubeIDE 事故与恢复：误点 Restore Defaults 清掉手动 include（FreeRTOS/BSP/App/cJSON/LV_CONF_INCLUDE_SIMPLE），.cproject 已由 AI 直接修复四处；Source Location 未受影响
- **agents.md 反复"丢失"真相**：该文件在 Step11 时代被 git 提交后从未更新，历次"还原"= git restore/discard 打回 HEAD 旧版；对策=每次板验后及时提交，正式副本存 D:\STM32F407ZGT6\IoTEdgeGateway_AGENTS副本.md
- ⏳→✅ 板验：PC 网卡手动 192.168.0.1/24（Win+R ncpa.cpl → 以太网 IPv4）→ AI 自制零安装接收器（D:\STM32F407ZGT6\UDP接收测试.bat + udp_receive_test.ps1，绑定 8080）→ 板插网线复位 → **电脑每 2s 收到 JSON from 192.168.0.10，StepE 板验通过**
- 板验插曲：网络调试助手收不到而脚本收到——排查优先级：防火墙拦该 exe（首次弹窗点取消）> 本机地址绑错网卡（VMware 虚拟网卡等）> 8080 端口冲突（与脚本同开）> 协议误选 TCP；后续用助手时注意
- **DHT11 真机延后**：模块引脚序 DATA/3V3/GND 与 P8 座 GND/18B20(PD3)/VCC3.3 不合（板载 R49 4.7K 上拉已就绪），无杜邦线暂无法转接；到货后乱序跳接 → `SENSOR_SIMULATE` 改 0 重编译即闭环；临时加的 DATA 电平诊断已删（曾引入 g_dht11_diag_level 于 bsp_dht11，已完全还原）
- **发布/订阅重构（StepE 板验发现的关键 bug）**：旧 xQueueSensor 单队列被 vGuiTask/vNetTask 两消费者 xQueueReceive 抢消息，各收一半 → UDP 温度序列与屏幕显示各自跳变、合起来才连续。重构 app_msg：删除队列，改为"最新值快照+序号跟踪"（app_sensor_publish / app_sensor_fetch_latest，临界区保护，消费者自持 last_seq 独立取数，seq 差可算漏拍）；app_msg_init/app_sensor_queue 移除，Step13 上云任务将来直接订阅。复验通过：串口/UDP/屏幕数值一致，UDP id 连续递增
- 模拟序列小数偶发 0.3/0.1 属 sensor_simulate 公式固有（t 按真实秒取模 + 任务循环耗时累积漂移，非 bug）；真实 DHT11 接入后不跑此公式

### 2026-12-07（Step15b：MQTT 客户端骨架）
- 规划定案：分层 app_mqtt（业务状态机）→ LwIP mqtt.c（官方实现）→ 传输层（本次以太网 / Step13 MN316 AT）；业务层传输无关，Step13 只换传输不改业务
- **lwipopts.h USER CODE 更新**：`LWIP_TCP 0→1`（MQTT 基于 TCP，必须重开）+ `LWIP_MQTT=1` + TCP 收紧（MEMP_NUM_TCP_PCB=2 / TCP_SND_BUF=2048 / TCP_WND=2048）；实测主 SRAM 仅 +1.4KB
- 新建 `App/app_mqtt.h/.c`：非阻塞状态机（DISCONNECTED --5s 节流重连--> CONNECTING --> CONNECTED）挂 vNetTask 10ms tick（NO_SYS 下必须与 MX_LWIP_Process 同任务调用）；连接成功自动订阅 `edge/property/set`(QoS1)；CONNECTED 态经发布订阅模型取最新采样→`edge/property/post`(QoS0, payload=app_pack 现有 JSON)；日志降噪（状态变化才打印、发布每 10 条 1 条）
- **LwIP 2.1.2 三个坑（已踩已解）**：①头文件在 `lwip/apps/mqtt.h` ②`task.h` 必须在 `FreeRTOS.h` 之后 ③`mqtt_client_t` 是不透明类型不能静态定义——用 `mqtt_client_new()`（mem_calloc）/`mqtt_client_free()`，断线重连=释放重建；枚举名是 `MQTT_CONNECT_ACCEPTED/DISCONNECTED/TIMEOUT`（不是 MQTT_CONNECTED）
- 连接参数集中在 app_mqtt.c 顶部宏：BROKER_IP=192.168.0.1:1883、clientId=edge-gw-001、keepalive=30s；**Step13 接 OneNET 只改这组宏**
- 编译：**Flash text 314.3KB/1MB（31%）；主 SRAM ~59KB/128KB（46%）**
- ✅ **板验通过**：PC mosquitto（D:\File\Mosquitto，conf=listener 1883 + allow_anonymous true）①broker -v 收到 `Received PUBLISH from edge-gw-001 'edge/property/post' (50 bytes)` ②`mosquitto_sub -h 127.0.0.1 -t edge/# -v` 每 2s 一条温湿度 JSON ③`mosquitto_pub -t "edge/property/set" -m test123` → 板子串口 `[MQTT] rx topic/payload` 回显
- **双 broker 大坑（耗了半天的根因）**：Windows 服务版 mosquitto 开机自启占 `127.0.0.1:1883`（默认拒绝匿名），与手动 broker（0.0.0.0:1883，板子连它）并存——sub/pub 连服务版、板子连手动 broker，互不相通（pub/sub 能互通、板子消息永远看不到）；netstat -ano 见两个 LISTENING PID 实锤；**修复：`net stop mosquitto` 停服务 + `sc config mosquitto start= demand` 改手动启动防开机复发**
- 操作速查（板验常态）：启动 broker `mosquitto.exe -c mosquitto.conf -v` → 看 `mosquitto_sub -h 127.0.0.1 -t edge/# -v` → 发命令 `mosquitto_pub -h 127.0.0.1 -t "edge/property/set" -m <json>`
- 板子端串口判据：`[MQTT] connected` → `subscribed "edge/property/set" (qos1)` → `[MQTT] pub #N`（N 连续递增=闭环稳定）

### 2026-12-07（Step4 补：DHT11 真机接入，改用 PA15）
- 起因：P8 专用座(GND/18B20(PD3)/VCC3.3)是母座且引脚序与模块(DATA/3V3/GND)不合；原理图里备用的 P9 红外座同为母座 → 用户改用 **P12 排针 pin21 = PA15** 接杜邦线，电源地由 P7 排针(3.3V/GND)引
- CubeMX（用户配）：PA15 = GPIO_Output + Pull-up + 默认 High + Label `DHT11_TEMP`；PD3 旧标签 `DHT11` 未删；SYS 仍是 Serial Wire，PA15 可用（PB3/PB4 同属 JTAG 组已在跑 SPI1 且板验通过）
- **生成前风险核查**：全局记忆 + agents.md 均记录 `LWIP/Target/ethernetif.c` 的 `ETH_RX_BUFFER_CNT=4U` 在 USER CODE 区外；逐文件扫描确认 main.c / stm32f4xx_it.c / main.h / lwipopts.h 的手写代码全在 USER CODE 区内；`.cproject` 手动 include 已提交可复原（工作区干净、无 stash、HEAD=b48acbf）
- 生成后实测：`ethernetif.c` 被覆盖回 12U（已恢复 4U + 注释，与 HEAD 一致）；`lwipopts.h` 多出模板行 `RECV_BUFSIZE_DEFAULT 2000000000`（NO_SYS/SOCKET=0 不参与编译，无害）；`.cproject` 只补了源码目录列表与 cpuclock=168；USER CODE 区、PHY_PRE_CONFIG 与手动 include 全部保留
- **代码**：`BSP/bsp_dht11.h` 新增数据脚映射（优先 `DHT11_TEMP_*`=PA15，标签缺失时回退 `DHT11_*`=PD3）；`BSP/bsp_dht11.c` 全量改用 `DHT11_DATA_Pin/DHT11_DATA_GPIO_Port`，时序逻辑零改动；预处理展开验证 = GPIOA(0x40020000) + PIN15(0x8000)，避免驱动误读仍被配置的 PD3
- 编译通过：生成后（模拟态）Flash text 314360B / 主 SRAM bss 58336B，与生成前一致；切到 `SENSOR_SIMULATE=0` 真实采样分支后 text 314928B / bss 58336B（sensor_simulate 被裁掉、dht11_read 链入，净增 568B）
- ✅ **板验通过（用户反馈「成功」）**：`SENSOR_SIMULATE=0` 真机采样生效，Step4 与 Step4 补一并闭环
- 遗留：①PD3 的 `DHT11` 标签仍在 .ioc 中，删它会再触发一次生成（又会覆盖 `ETH_RX_BUFFER_CNT`），暂不清理 ②`app_tasks.c` 真实采样分支在 `dht11_read` 失败时仍会复制未初始化的 d 数值到 msg（GUI/MQTT 靠 msg.valid 挡住），后续可加失败清零

### 2026-12-08（Step13 MN316 尝试：未板验完成，挂起转 ESP8266）
- **路线决策**：原计划 Step13 走 MN316 上 OneNET；实测发现硬件与规划文档不符，且 MQTT 阶段卡住 → 改走 **Step14 ESP8266**，MN316 代码留存分支不丢
- **模块实况（修正规划文档两处错误）**：
  - 手上的模块是 **XXWLNB_MN316 带底板**，实测 `AT+CGMR` = **`MN316-DBRD-MBRH1S02`**
  - **是 NB-IoT 不是 Cat.1**（规划文档与 agents.md 旧记载均误写 Cat.1）
  - **峰值电流 0.5A 不是 2A**（发射 23dBm 约 220mA）；"必须独立 5V/2A 电源"是按 Cat.1 模块（ML305A/ML307A）写的，对本模块属过度要求
  - **VIN 3.3~7V**，USB 充电头 5V 可直接喂 VIN，不会烧（无引出 VBAT 脚）
- **接线（4 根杜邦线，官方手册照片确认）**：模块 VIN→板载 URAT6-TTL 座 `3V3`(排针4脚)、GND→`GND`(3脚)、TXD→`RX`(2脚=PC7/U6_RX)、RXD→`TX`(1脚=PC6/U6_TX)；TX/RX 交叉，3.3V TTL 直连无需电平转换；RST/ADC/STATE/DBG 脚悬空
- **云平台**：改用 **欣旭云 `cloud.xinxuiot.com`**（手册配套，非 OneNET；OneNET 需算 Token 签名且物模型类型校验严格，先跑通再考虑）。模型是"一个主题装一个数据点、消息体为纯值字符串"（如主题 `MN316_MQTT_Get_Temp` 值 `"25.5"`）→ **用纯值而非 JSON，正好避开 MN316 `AT+MQTTPUB` 发 JSON 时内层双引号与 AT 参数双引号冲突的转义坑**
- **代码（`wip/mn316-att` 分支 commit `30249ed`，勿合入 master）**：
  - `BSP/bsp_mn316.c/.h`：UART6(9600 8N1) 中断单字节接收 + 512B 环形缓冲 + 按 `\n` 切行（满时丢新字节保已收响应完整）+ 发送自动补 `\r\n`
  - `App/app_cloud.c/.h`：非阻塞 AT 状态机 `AT→CGMR→CPIN→APN(默认跳过)→CEREG→CGATT→CSQ→MQTT_CONN→SUB_*→RUNNING`；失败退避重走；下行解析 `Work_Mode` 改上报周期 + 蜂鸣器主题 `on`/`off`；上报用 `msg.valid` 挡脏数据
  - `App/app_tasks.c`：新增 `vCloudTask`（768字 prio2）+ `APP_ETH_ENABLE`/`APP_CLOUD_ENABLE` 通道开关
- **实测已通（串口证据）**：`AT`→`CGMR`(返回 MN316-DBRD-MBRH1S02)→`CPIN`(+CPIN:READY)→`CEREG`→`CGATT`→`CSQ` **全部成功，网络注册 OK**；上电 URC 有 `^SIMST:1`、`+CGEV:ME PDN ACT 0`、`+CTZEU`（拿到基站时间）
- **卡点**：`MQTT_CONN` 阶段未验证通过。疑因 ①ONEMO 指令方言不对（备选 `CLOUD_AT_DIALECT=2` 用 `AT+MQTTCFG`+`AT+MQTTOPEN`）②公共 broker 匿名策略；诊断开关 `CLOUD_DIAG_PUBLIC_BROKER=1` 指向 `broker-cn.emqx.io:1883`
- **板验踩坑（都是 AI 引入的回归，教训记档）**：
  1. **`+CEREG:0,0`（未注册）被误判成功**：期望串配成 `"+CEREG"` 被通用兜底命中 → 改为显式解析最后一个逗号后的数字，只认 1/5
  2. **`+CGATT:0` 永远匹配不上**：期望串写死 `"+CGATT: 1"`（带空格），模块实际返回无空格 → 改为解析冒号后数字
  3. **`MQTT_CFG` 空状态无限 retry**：ONEMO 方言下该状态不发指令却仍在等 `OK` → 改为直接跳过
  4. **手动设 APN 导致 AT 全部无响应**：上一版日志已有 `+CGAPNRC`/`+CGEV:ME PDN ACT`，说明模块自带 APN 且 PDP 已激活；多此一举发 `AT+CGDCONT` 反而拆掉已激活上下文、触发重新附着甚至模块重启 → `CLOUD_APN_ENABLE` 默认 0。**教训：动手前先看实测日志证据，别按通用经验加步骤**
  5. **`ethernetif.c` 注释被误删**：还原后确认注释与 `ETH_RX_BUFFER_CNT=4U` 均完好，未进入任何提交
- **分支处置**：`git checkout -b wip/mn316-att` → 提交 10 文件(+1125/-28) → `git checkout master`；master 工作区干净、HEAD 仍 `8fc25ba`，编译验证 Flash text 314928B / bss 58336B（与 Step15b 基线一致，确认无 MN316 残留）
- **NB-IoT 关键限制（影响后续无线方案选型）**：物联网卡是运营商内网地址（10.x / 100.64.x CGNAT），**无法连电脑本地 192.168.x.x，也无法被外部入站连接**；只能主动向外连公网可达服务器。要连自己电脑的 broker 需 ngrok/frp 隧道或云服务器转发

---

### 2026-12-08（Step14 ESP8266 WiFi 上云：板验通过）

- **路线修正**：原计划 UART4(PA0/PA1) → 改 **USART6(PC6/PC7)**。原因：P13 的 CH_PD 与 PF14(FSMC_A8) 同网络，SRAM/LCD 刷屏会翻转 A8 把模块复位；USART6 座(URAT6-TTL)独立，与 SRAM/PA1/B1 全解耦。
- **接线（8 脚模块 3V3/RST/EN/TX/RX/IO0/IO2/GND）**：USART6 的 3V3/GND/TX/RX 四线；**EN 必须接 3.3V**（P7 排针另取）；RST 悬空；**IO0/IO2 悬空**（IO0 拉低会进下载模式）；模块只能 3.3V。
- **代码**：
  - 新增 `BSP/bsp_esp8266`：USART6 单字节中断 + 1024B 环形缓冲；AT 行解析 + `+IPD,<len>:` 分帧；**普通模式 AT+CIPSEND（非透传）**，AT 随时可响应，下行分帧明确。
  - 新增 `App/app_cloud`：`PROBE→WIFI→TCP→MQTT→SUB→ONLINE` 状态机，手搓 MQTT CONNECT/SUBSCRIBE/PUBLISH/PINGREQ，20s 心跳，失败 5s 退避、连续 3 次 `AT+RST`；QoS0。
  - `app_tasks`：`vNetTask`→`vCloudTask`（1024 字 prio2）；`app_udp.c`/`app_mqtt.c` 用 `#if APP_NET_ETH` 留档；build.ps1 去掉 LwIP；`.cproject` 补回 LVGL/cJSON 源目录。
  - `app_secrets.h` 加 `.gitignore`，新增 `app_secrets.example.h` 模板。
  - `gui_home`：新增 cloud 状态行（WiFi/TCP/MQTT/online+云端地址/retry），online 显示 broker 域名而非本机 IP。
- **板验结果**：PC mosquitto（`D:\File\Mosquitto`，`listener 1883`+`allow_anonymous true`）收到 `edge/property/post` 每 2s JSON；`mosquitto_pub -t edge/property/set` 板端 `[CLOUD] rx ...` 回显；日志 `AT version:1.7.4.0 → [WIFI] connected → [TCP] connected → connack ok → online`。
- **坑（重要）**：CubeMX 两次重新生成都把 **`Middlewares/LVGL`、`Middlewares/cJSON` 整目录删除**，同时清掉 `.cproject` 的 sourcePath。恢复：`git checkout -- Middlewares/LVGL Middlewares/cJSON Middlewares/lvgl.mk`，再补 `.cproject` 两个 sourcePath。**以后每次 CubeMX 生成后必须先查这两处**。
- **编译**：text 267020B / data 66192B（含 CCM 64KB）/ bss 41312B，0 警告。
- **Step14b 巴法云（同日板验通过）**：
  - 参数：`mqtt.bemfa.com:9501`，**clientId=用户私钥(UID)**，用户名/密码留空；主题 `DEMOTEST`；上行 `DEMOTEST/up`，设备订阅基础主题 `DEMOTEST`，控制端发 `DEMOTEST/set`。
  - 免费版约 **10 条/分钟** → `CLOUD_PUB_MS=10000`，本地 GUI 仍 2s。CONNACK 日志不再打印 UID。
  - 旧 socket 误判修复：ESP 不随 MCU 复位，`AT+CIPCLOSE` 会回 `CLOSED`。probe 顺序改为 **CIPCLOSE → CIPMODE=0 → CWMODE=1 → CIPMUX=0**（已连接时 CIPMUX 会失败）；并在 CIPCLOSE / CIPSTART 成功后 / SUBACK 后三处清 `s_link_lost`。
  - GUI 用 `app_cloud_host()` 显示 broker，本机 IP 只留在串口日志。
  - 编译：text 267196B / data 66192B / bss 41328B，0 警告。
- **Step14c 下行命令（同日板验通过）**：
  - `handle_publish()` 原来算完主题长度没执行 `pos += tl`，payload 从主题开头算起（日志出现 `DEMOTEST"{""cmd""...`）；已修。
  - 巴法云控制台会把 JSON 再包一层引号并双写内部引号（`"{""cmd"":""led"",""val"":1}"`），`cloud_cmd_unescape()` 在首次解析失败后剥外层引号并把 `""` 还原为 `"`。
  - 支持：`{"cmd":"led","val":1}`、`{"cmd":"beep"}`、`{"cmd":"interval","val":30}`（10~300s）、纯文本 `on/off`；LED0=PE3 低电平亮，BEEP=PG7 高电平响 200ms。
  - 编译：text 268180B / data 66196B / bss 41324B，0 警告。
- **Step17-IWDG（同日板验通过）**：
  - 新增 `BSP/bsp_iwdg.c/.h`：寄存器实现，不动 CubeMX（避免再次生成删 `Middlewares`）。`PR=4`（LSI/64=500Hz）、`RLR=4000` → 标称 8s，LSI 偏差下约 5~16s。
  - `app_tasks.c` 新增 `vWatchdogTask`（256 字、prio 1，与 GUI 同级），每 1s `bsp_iwdg_refresh()`。
  - `main.c` 在 `app_tasks_create()` 之后、`vTaskStartScheduler()` 之前 `bsp_iwdg_init()`。
  - 能力边界：单任务喂狗，属系统级看门狗，能抓调度器停摆/死循环/HardFault 挂死；不能抓“某低优先级任务单独卡死、其他任务仍在喂狗”。任务级签到留作后续增强。
  - 验证：烧录后稳定运行 >30s 无复位；用户跳过了“注释 refresh 强制复位”的反向验证。
  - 编译：text 268284B / data 66196B / bss 41324B，0 警告。
- **Step16-断网续传（W25Q128，板验通过）**：
  - 新增 `App/app_offline.c/.h`：占用 W25Q 尾部 4MB（`0x00C00000` 起），256B 定长槽位 × 16384 条。
  - 记录头 16B：`magic(2) state(1) seq(4) len(2) payload_crc(2) header_crc(2)`，CRC16-CCITT。
  - 两步提交：先整条写 `WRITING`，再二次编程头为 `COMMITTED`；**头 CRC 只覆盖 seq/len/payload_crc，不覆盖 state**，保证二次编程只有 state 位 1→0，符合 NOR 约束。
  - 补传成功后只把 state 改 `SENT`（1→0，无需擦除）；若擦除/掉电发生在标记前，最坏重发一条，即 at-least-once。
  - 上电只扫 16B 头重建读写指针，不单独落盘索引；写指针首次启用前对齐到下一扇区，避免擦除误伤未发送记录。
  - 缓存满时丢弃新数据、保留最老未发送数据，`dropped` 计数诊断。
  - `app_cloud.c`：非 ONLINE 态按 `s_pub_ms` 缓存最新采样；ONLINE 优先 `offline_cache_peek/pop` 补传，补传失败不 pop；实时发送失败也先写缓存，补传与实时上报共用 10s 节流。
  - **并发修复（掉电归零的真因）**：`storage_selftest()`（sensor，prio 2）与 `offline_cache_init()`（cloud，prio 2）会同时操作 SPI1，片选/字节交错导致上电扫描读到脏数据、`pending=0`；随后首次写缓存又擦掉 sector 0。`bsp_spi1_w25q.c` 增加 `s_w25_lock` 互斥，`main.c` 在创建任务前 `w25_init()` 建锁，所有 W25Q API 串行化。
  - 验证：离线 60s 产生 `[CACHE] save pending=N`，恢复后 `[CACHE] replay seq=... left=...` 递减到 0；整板掉电重启后 `[CACHE] init pending=N` 保留，联网继续补传。加锁后掉电前 4 条 pending、重启仍为 4，补传从 `seq=5` 开始、`left=3`——`seq` 是全局单调记录号（历史 SENT 记录已把 max_seq 推到 4），不是 pending 下标，属正常。
  - 编译：text 272028B / data 66196B / bss 41628B，0 警告。
- **内存审计（mem 命令，板验数据）**：
  - 新增 `{"cmd":"mem"}`：打印 FreeRTOS 堆余量/历史最小值、各任务栈高水位、LVGL 堆使用，便于后续缩栈/缩堆前先看真实数据。
  - 实测：FreeRTOS heap free=14616B / min=14064B；栈余量 key=366、sensor=344、cloud=800、gui=1590、wdg=233 字；LVGL total=65536 / free=59056 / max_used=2885 / frag=1%。
  - 结论：主 SRAM、Flash、外挂 SRAM 均无压力；本轮不做缩栈/缩堆，CCM 64KB 与 2×40 行双缓冲保持不变。
- **Step17-OTA 阶段1（Bootloader，板验通过）**：
  - 分区：Bootloader `0x08000000~0x0800FFFF`（64KB，S0~S3）；Application `0x08010000~0x080FFFFF`（960KB，S4~S11）。OTA 永远不会擦除 Bootloader。
  - `Bootloader/boot_main.c`：裸机 HSI 16MHz，只用 USART1(PA9/PA10) 日志 + PE3 错误指示 + 应用向量校验 + 跳转；提供 `SystemInit` 和 FreeRTOS 三个异常入口空实现，不依赖 HAL/FreeRTOS/LVGL。
  - 应用：`STM32F407ZGTX_FLASH.ld` 改为 ORIGIN=0x08010000 / LENGTH=960K；`main()` 首行 `SCB->VTOR=0x08010000`，确保中断向量指向应用。
  - 板验：应用区未烧好时读到 `sp=0xFA0FF181 pc=0xF8A6F881` → `invalid app`，停在 Bootloader 闪 PE3；烧好应用后 `sp=0x20020000 pc=0x08043CE5` → `jump to app`，应用正常启动。
  - `flash_ota.ps1`：自动编译两端、必要时由 ELF 生成 app bin、Bootloader→0x08000000、应用→0x08010000；支持 `-AppOnly/-BootOnly/-NoBuild/-DryRun/-EraseAll/-Mode`。`-EraseAll` 会擦掉 Bootloader，因此与 `-AppOnly` 互斥，擦除后默认同时烧两份。
  - 兜底：SWD `mode=UR` 复位期间连接；全片擦除 `-e all` 可救砖；**不要开 RDP/禁用 SWD**，这是唯一容易自锁的操作。
  - 编译：Bootloader text 1320B / bss 1568B；应用 text 272644B / data 66196B / bss 41652B，0 警告。
- **Step17-OTA 阶段2（下载 + 搬运，板验通过）**：
  - W25Q 布局：元数据 A/B `0x00100000/0x00101000`，暂存区 `0x00200000` 2MB，备份预留 `0x00400000` 2MB，断网缓存 `0x00C00000` 4MB。
  - `app_ota.c`：巴法云下行 `{"cmd":"ota","host":...,"port":...,"size":...,"crc":"0x..."}`；关闭 MQTT、元数据置 EMPTY、预擦暂存区、`AT+CIPSTART` 普通模式按 `+IPD` 接收、1KB 边收边写 W25Q、CRC32 校验、写 READY、复位。接收环 8KB + 溢出标志；连续接收每 8KB 让出 CPU 喂狗。
  - `ota_server.py`：电脑 TCP 9000 发送 app bin，自动打印 size/CRC 和巴法云命令；`flash_ota.ps1 -BootOnly` 现在也会由 ELF 生成 app bin。
  - Bootloader：`boot_w25q.c`（PB3/4/5 + PG8，4MHz）、`boot_flash.c`（S4~S11，32 位编程+回读）、`boot_ota.c`（元数据 A/B + seq、暂存 CRC、搬运、回读 CRC、向量校验、DONE；擦/写循环喂 IWDG）。
  - 板验：`[OTA] rx 341012/341012` → `ready`；`[BOOT] ota READY size=0x00053414 crc=0x9DEA14F1` → `crc ok` → `erase app` → `write 0x...` → `done` → `jump to app`；应用重新 `[CLOUD] online`。
  - 踩坑：`boot_ota_try_update()` 前漏调 `boot_w25q_init()`，SPI1 未使能，卡在 `[BOOT] ota check`；已补初始化并给 `spi_xfer` 加超时，异常时读 0xFF → 无 OTA → 跳应用，不再死等。
  - 当前大小：应用 text 274804B / data 66196B / bss 51460B；app bin 341012B；Bootloader text 4020B / bss 5664B。
  - 备注：OTA 过程中 `[DHT11] no response`、`temp/humi=null` 与 OTA 无关，传感器接线/时序问题后续单独排查。
  - OTA 失败场景：F1（坏 CRC）**未有效验证**——服务器未连通，日志只到 `[OTA] tcp connect failed`，没有进入下载/CRC 校验；F2（服务器未开）通过，`tcp connect failed` 后自动重连；F3 下载中断电、F4 搬运中断电、F5 重复 OTA **等待测试**。
- **下一步**：Step18 整体验收（长稳 + OTA 失败场景：坏 CRC、下载中断电、搬运中断电）；TF 卡到货后可加 FatFS 导出/长期日志（非必需）。

### 2026-12-11（Web-Dashboard 需求记录，暂缓实施）

> 方案变更：同日后决定移除循迹模块，本节中循迹实时/历史曲线、`trackclr` 控制及“LCD 与网页循迹一致”验收条目同步取消；第一期网页范围调整为温湿度、超声波和 LED/蜂鸣器/上报周期控制，详见下一节。

- **目标**：增加本地网页仪表盘，接收并展示单片机经 ESP8266/巴法云上行的数据，同时提供现有设备控制命令；先在电脑本地运行，后续可迁移云服务器，当前不要求公网部署。
- **推荐架构**：`单片机 → ESP8266 → 巴法云 MQTT ↔ 本地 Python 桥接服务 ↔ WebSocket/HTTP ↔ 浏览器`。浏览器不直接连接 `mqtt.bemfa.com:9501`，巴法云私钥只保存在后端，不进入前端源码或 Git。
- **技术选型建议**：Python + FastAPI + paho-mqtt + SQLite + WebSocket；前端原生 HTML/CSS/JavaScript + ECharts；本地默认绑定 `127.0.0.1`，以后云部署再增加 HTTPS/WSS 和登录认证。
- **第一期实时展示**：温度/湿度、超声波距离（cm）、循迹累计黑条数及增量、最后数据时间/数据年龄、桥接连接状态、推测设备在线状态。后端连接巴法云不等于设备在线，设备状态以最后一包数据时间推测。
- **第一期历史功能**：SQLite 保存上行记录和原始 JSON；温度/湿度/距离曲线，循迹累计值和增量曲线；1h/6h/24h/7d 时间范围；CSV 导出；断网补传数据需要识别和去重。当前没有可靠采样时间戳，曲线先使用服务端接收时间，并标注补传数据。
- **第一期控制功能**：LED、蜂鸣器、上报周期 10~300s、清空循迹累计值；清空操作需二次确认并记录操作日志。设备目前没有命令 ACK，网页只能显示“已发送至 MQTT，等待状态变化确认”，不能伪造执行成功。
- **诊断区域**：最近原始 JSON、解析异常、命令发送记录、MQTT/WebSocket 重连记录，便于排查重复补传、字段格式和清空计数问题。
- **数据兼容**：第一期兼容当前 `temp/humi/dist/track` 字符串格式（含 `dist="45 cm"` 和 `null`），后端统一转换为数值类型供前端使用；后续固件可演进为 `temp_c/humi_pct/dist_cm/track_total` 数值字段，但需保持兼容解析。
- **暂不实施**：网页上传固件并触发 OTA、网页实时 OTA 进度、网页内存诊断结果、多用户/多设备管理。OTA 进度目前仅供 LCD，`mem` 结果目前仅输出串口，网页展示均需固件新增上报和 ACK 协议。
- **实施前置验证**：巴法云以私钥作为 clientId，本地桥接与单片机同时连接可能互踢。先验证后端订阅 `DEMOTEST/up` 时设备是否持续在线，再验证后端下发命令的主题方向；设备订阅基础主题 `DEMOTEST`，控制台 `/set` 路径不能直接等同于桥接发布路径。若互踢，再评估巴法云官方 WebSocket/API、独立凭据或本地 MQTT Broker 桥接，不在未验证前硬上。
- **第一期验收**：网页持续刷新传感器数据；刷新页面不丢历史；现有命令可下发；清空循迹后 LCD 与网页累计值一致；后端断线重连不要求重启单片机；私钥不出现在浏览器和 Git 中。

### 2026-12-11（Step19-US：移除循迹，超声波改独立 TIM2）

- **硬件决策**：循迹模块移除，NTC 测温继续暂缓，只保留 DHT11 与 HC-SR04；母对母杜邦线可用，不再占用 OV2640 母座。超声波新接线定为 `TRIG=PB11(P7-5)`、`ECHO=PB10(P7-7)/TIM2_CH3`，旧 `PE5/PA4/PA6` 配置删除。
- **根因澄清**：此前距离翻倍是 DWT 计数频率写死 84、实际 HCLK=168MHz；EEPROM 覆盖是地址冲突，循迹不计数是 EXTI 配置与驱动模型不一致，并非三者都由 DHT11 共用时钟导致。TIM2 硬件输入捕获后，测距不再依赖 DWT 计数频率。
- **P0/P1 问题处置**：
  1. AT24C02 `0x00` 同时被开机自检和循迹记录使用——随循迹功能删除而消失，不再单独修。
  2. 循迹保存/清空在关中断状态执行软件 I2C 与 `vTaskDelay`——随循迹功能删除而消失。
  3. PA6 仅上升沿与双边沿锁定驱动不匹配——随循迹功能删除而消失。
  4. 超声波一次无回波后 `s_busy` 可能永久不复位、`US_TIMEOUT_US` 未使用——**已修复**：TIM2 版本按 24.2ms 超时丢弃残局，下一周期可重新触发，无效测距单独标记。
  5. DHT11 的 `msg.valid` 同时阻止其他传感器上屏/上云/缓存——**已修复**：新增 `distance_valid`，GUI/cloud/offline 不再用 DHT11 有效性拦截超声波。
  6. `mem` 从 cloud 任务调用 `lv_mem_monitor` 破坏 LVGL 单任务边界——**仍待修**，LVGL 诊断应转交 GUI 任务。
  7. KEY3 长按清空循迹同时触发蜂鸣器——随循迹清空功能删除而消失，KEY3 恢复仅控制蜂鸣器。
  8. DWT 频率已统一使用 `SystemCoreClock / 1000000`，不再硬编码 84/168；DWT 只负责 10us TRIG 脉冲，回波宽度完全由 TIM2 CCR3 计算。
- **CubeMX 目标配置**：TIM2 内部时钟、PSC=83（TIM2_CLK=84MHz→1MHz）、ARR=0xFFFFFFFF、CH3 直接输入捕获、双边沿、Filter=0xF、不开 DMA，TIM2 全局中断优先级 6；PB11 推挽输出默认低，PB10 为 TIM2_CH3；关闭不再使用的 EXTI4/EXTI9_5 中断。
- **生成后检查**：确认 `Middlewares/LVGL` 与 `Middlewares/cJSON` 未被 CubeMX 删除，`.cproject` 两个 sourcePath 保留，USER CODE 区内容完整；本次仍被删除，已从 Git 恢复。
- **CubeMX 防删除策略**：Code Generator 关闭 `Delete previously generated files when not re-generated`，生成前保持干净 Git 基线、生成后检查差异；手工第三方库迁移已在 Step20 完成。
- **已完成代码清理**：删除 `bsp_track.*`、track 快照字段、JSON `track`、`trackclr`、KEY3 长按和 LCD 循迹卡片；LCD 第 4 页改为单页 ULTRASONIC，超时显示 `---`；`bsp_ultrasonic` 已改为 PB11/PB10/TIM2_CH3，网页需求中的循迹条目已取消。JSON 在测距无效时上报 `dist="null"`。
- **编译结果**：`BUILD OK`，`text 281052 / data 66200 / bss 51664`，0 警告；Middlewares/LVGL 与 cJSON 已从 Git 恢复并板验通过，随后于 Step20 迁至 ThirdParty。
- **板验清单**：30/60/100cm 距离与尺量对比；遮挡/移开目标使模块无回波后应显示 `dist="null"`、LCD `---`，恢复目标后下一周期自动恢复；拔掉 DHT11 时超声波仍应上屏、上云和缓存；KEY3 仅切换蜂鸣器；云端 `trackclr` 不再识别。
- **暂缓事项**：`app_tasks.c`/`app_cloud.c` 结构拆分、构建脚本可移植化、LVGL 诊断跨任务修复和文档全面同步，在传感器正确性修复后另行批准执行。

### 2026-12-11（Step20：LVGL/cJSON 迁移到 ThirdParty）

- **背景**：CubeMX 多次重新生成会删除手工放在 `Middlewares` 下的 LVGL/cJSON；Step19 超声波已板验正常，本次单独迁移第三方库，不混入业务代码修改。
- **目录迁移**：`Middlewares/LVGL → ThirdParty/LVGL`（386 文件），`Middlewares/cJSON → ThirdParty/cJSON`（2 文件），`Middlewares/lvgl.mk → ThirdParty/LVGL/lvgl.mk`；`Middlewares` 当前为空，可继续留给 CubeMX 自管理组件。
- **CubeIDE**：`.cproject` 的 Debug/Release include path 均改为 ThirdParty；两个配置均显式保留 `ThirdParty/LVGL`、`ThirdParty/cJSON` sourcePath。目录移动时 IDE 曾自动删除旧 sourcePath，已补回新路径。
- **GCC**：`.codebuddy/build.ps1` 的 LVGL/cJSON include 与源码收集路径全部改为 ThirdParty；应用 C 源码无需修改，头文件仍按 `lvgl.h`、`cJSON.h` 引用。
- **验证**：完整 GCC `BUILD OK`，`text 281052 / data 66200 / bss 51664`，与迁移前完全一致，0 警告；旧路径只剩 agents.md 历史记录。
- **后续 CubeMX 注意**：ThirdParty 不属于 CubeMX 中间件管理目录，可避免源码被清理；但 `.cproject` 仍可能被重写，生成后仍需确认 ThirdParty sourcePath/include path。建议保持生成前 Git 基线，不使用未经检查的整文件覆盖。

### 2026-12-11（Step21：mem 命令的 LVGL 跨任务修复）

- **基线提交**：Step19 超声波 + Step20 ThirdParty 迁移已提交为 `418f282 feat: 完善超声波测距并迁移第三方库`。
- **原问题**：cloud 任务收到 `{"cmd":"mem"}` 后直接执行 `app_tasks_log_mem()`，其中的 `lv_mem_monitor()` 与 GUI 任务并发访问 LVGL 内存分配器，违反 LVGL 单任务访问约定。
- **修复方式**：命令入口不变；`app_tasks_log_mem()` 只立即输出 FreeRTOS 堆和各任务栈高水位，末尾置 `volatile s_gui_mem_req`；GUI 主循环调用 `gui_process_mem_request()`，在 LVGL 初始化完成后由 GUI 任务执行 `lv_mem_monitor()` 并输出结果。重复请求允许合并，不新增任务、队列或动态内存。
- **编译结果**：`BUILD OK`，`text 281100 / data 66200 / bss 51664`，较基线仅 text +48B，0 警告。
- **板验要点**：巴法云发送 `{"cmd":"mem"}`，应先看到 FreeRTOS/任务栈日志，随后看到 `[MEM] LVGL total/free/max_used/frag`；LCD 翻页和超声波刷新应保持正常，无 HardFault/IWDG 复位。

## 资源备忘

- Flash 1MB / 主 SRAM 128KB / CCM 64KB / 外部 SRAM 1MB / W25Q128 16MB
- 当前占用（Step17 OTA 阶段2，GCC `-Og`）：应用 text 274.8KB + CCM 64KB 加载镜像；app bin 341012B；Bootloader text 4KB；主 SRAM bss+data ~51.5KB/128KB（40%）；CCM 64KB 满载（LVGL 堆）；外部 SRAM 绘制缓冲 51KB；W25Q：元数据 8KB、暂存 2MB、备份预留 2MB、断网缓存 4MB，余约 8MB；LwIP 移除后比 Step15b 少约 48KB Flash
- 浮点 printf 需链接器加 `-u _printf_float`（未加，全整数输出；cJSON 数值用字符串规避）
- TF 卡（SDIO）启用前需将时钟树 PLL /Q 改为 7 → 48MHz
- 以太网：**Step14 起停用**（CubeMX ETH/LwIP 已关，LwIP 源码已删）；如恢复走 git 历史，注意 PA1 仍由 B1 在 U4_RX 与 RMII_REF_CLK 间二选一
- **DHT11**：数据脚 **PA15**（P12 排针 pin21，CubeMX Label `DHT11_TEMP`），P8 专用座(PD3)弃用；无板载上拉，靠 GPIO 内部上拉/模块自带 4.7K；`SENSOR_SIMULATE=0`
- **agents.md 是 git 跟踪文件（小写文件名）**：每次板验通过后随代码一并提交，防止 git restore 打回旧版；正式副本 D:\STM32F407ZGT6\IoTEdgeGateway_AGENTS副本.md
- 剩余步骤：**17 OTA**（IWDG、断网续传已完成）→ **18 验收**；TF 卡到货后可加 FatFS 导出/长期日志（SDIO 前先把 PLL /Q 改 7 → 48MHz，非断网续传必需）；Step5/6 挂起等 RS485；Step13 MN316 挂起（代码在 `wip/mn316-att` 分支，`MQTT_CONN` 未通）
- **MN316 硬件认知（`wip/mn316-att` 分支，2026-12-08 实测）**：XXWLNB_MN316 带底板，固件 `MN316-DBRD-MBRH1S02`，**NB-IoT 非 Cat.1**，峰值 0.5A 非 2A，VIN 3.3~7V 可吃 5V；4 线接板载 URAT6-TTL 座（VIN→3V3、GND→GND、TXD→PC7/RX、RXD→PC6/TX）；**手动设 APN 会拆掉模块已激活的 PDP 上下文致 AT 无响应**；NB 卡是运营商内网地址，无法连电脑本地、无法被入站连接
- **无线方案注意**：MN316(NB-IoT) 与 ESP8266(WiFi) 是两条独立上行通道；Step14 起 ESP8266 改走 **USART6(PC6/PC7)**，与 PA1/B1/以太网彻底解耦；通道选择宏为 `APP_NET_ETH`（`app_config.h`，当前 0）
