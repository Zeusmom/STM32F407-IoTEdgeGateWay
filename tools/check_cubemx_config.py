# ******************************************************************************
# * @file    check_cubemx_config.py
# * @brief   核对硬件配置、生成代码和构建路径
# *
# *  - 检查关键引脚、启动顺序、中断入口及应用向量表位置。
# *  - 对照命令行构建与开发环境的源码和头文件目录，提示需人工复核的网络配置。
# ******************************************************************************
"""检查 CubeMX 生成配置与手工维护的工程路径是否仍匹配。"""

from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
errors = []
warnings = []


def require(condition, message):
    if not condition:
        errors.append(message)


def read(name):
    try:
        return (ROOT / name).read_text(encoding="utf-8-sig")
    except OSError as exc:
        errors.append(str(exc))
        return ""


ioc = set(read("IoTEdgeGateway.ioc").splitlines())
required_ioc = {
    "PC2.GPIO_Label=RS485_DE": "外接 MAX3485 DE",
    "PC3.GPIO_Label=RS485_RE": "外接 MAX3485 /RE",
    "PG6.GPIO_Label=ONBOARD_485_RE": "板载 MAX485 方向控制",
    "PC6.Signal=USART6_TX": "USART6 TX",
    "PC7.Signal=USART6_RX": "USART6 RX",
    "USART6.BaudRate=9600": "Modbus 波特率",
    "PE3.GPIO_Label=LED0": "PE3 的 LED0 标签",
    "PG8.GPIO_Label=W25_CS": "PG8 的 W25Q 片选标签",
    "PB8.GPIO_Label=IIC_SCL": "PB8 的软件 I2C 时钟标签",
    "PB9.GPIO_Label=IIC_SDA": "PB9 的软件 I2C 数据标签",
    "PB10.Signal=I2C2_SCL": "PB10 的 I2C2 时钟配置",
    "PB11.Signal=I2C2_SDA": "PB11 的 I2C2 数据配置",
    "PF6.GPIO_Label=KEY3": "PF6 的 KEY3 标签",
    "PF7.GPIO_Label=KEY2": "PF7 的 KEY2 标签",
    "PF8.GPIO_Label=KEY1": "PF8 的 KEY1 标签",
    "PF9.GPIO_Label=KEY0": "PF9 的 KEY0 标签",
    "PG7.GPIO_Label=BEED": "PG7 的蜂鸣器标签",
    "PA5.GPIO_Label=T_CLK": "触摸时钟",
    "PB0.GPIO_Label=T_CS": "触摸片选",
    "PB1.GPIO_Label=T_MOSI": "触摸 MOSI",
    "PB2.GPIO_Label=T_MISO": "触摸 MISO",
    "PF11.GPIO_Label=T_PEN": "触摸 PEN",
    "PG8.PinState=GPIO_PIN_SET": "W25Q 片选默认高电平",
    "TIM7.Prescaler=83": "TIM7 预分频",
    "TIM7.Period=999": "TIM7 周期",
}
main_h = read("Core/Inc/main.h")
for token, description in required_ioc.items():
    require(token in ioc, f"CubeMX 配置缺少{description}: {token}")
    if ".GPIO_Label=" in token:
        pin, label = token.split(".GPIO_Label=")
        for suffix, value in (("Pin", "GPIO_PIN_" + pin[2:]), ("GPIO_Port", "GPIO" + pin[1])):
            macro = label + "_" + suffix
            require(re.search(rf"^#define\s+{macro}\s+{value}\b", main_h, re.M),
                    f"main.h 缺少或改变了 {macro} {value}")

def without_comments(source):
    return re.sub(r"/\*.*?\*/|//[^\n]*", " ", source, flags=re.S)


main_c = without_comments(read("Core/Src/main.c"))
previous = -1
for token in ("MX_GPIO_Init", "MX_TIM7_Init", "MX_USART1_UART_Init",
              "MX_SPI1_Init", "MX_FSMC_Init", "MX_RTC_Init", "MX_I2C2_Init",
              "MX_USART6_UART_Init", "w25_init", "app_tasks_create", "bsp_iwdg_init", "vTaskStartScheduler"):
    call = re.search(rf"^\s*{token}\s*\(\s*\)\s*;", main_c, re.M)
    require(call, f"main.c 缺少调用 {token}")
    if call:
        require(call.start() > previous, f"main.c 启动顺序改变，请检查 {token}")
        previous = call.start()
require(re.search(r"SCB->VTOR\s*=\s*0x08010000[Uu]?;", main_c), "应用向量表地址不匹配")
require("RCC_RTCCLKSOURCE_LSE" in read("Core/Src/stm32f4xx_hal_msp.c"), "RTC 时钟源应为 LSE")
irq = without_comments(read("Core/Src/stm32f4xx_it.c"))
require(re.search(r"^#define\s+HAL_ETH_MODULE_ENABLED\b",
                  without_comments(read("Core/Inc/stm32f4xx_hal_conf.h")), re.M),
        "CubeMX 重新生成后需恢复 HAL_ETH_MODULE_ENABLED")
for call in ("HAL_ETH_IRQHandler(&heth)", "HAL_TIM_IRQHandler(&htim7)", "HAL_UART_IRQHandler(&huart6)"):
    require(call in irq, f"缺少中断处理 {call}")

network = without_comments(read("App/Network/network_task.c"))
lwip = without_comments(read("LWIP/App/lwip.c"))
for token in ("MX_LWIP_Init", "MX_LWIP_Process"):
    require(re.search(rf"^\s*{token}\s*\(\s*\)\s*;", network, re.M), f"网络任务缺少调用 {token}")
    require(re.search(rf"\bvoid\s+{token}\s*\(\s*(?:void)?\s*\)\s*\{{", lwip),
            f"lwip.c 缺少入口 {token}")

batch = read("build.bat")
gcc_paths = {path.replace("\\", "/") for path in re.findall(r'-I%PROJ%\\([^"\s]+)', batch)}
for folder in ("App", "BSP"):
    require(f'call :add_dir "%PROJ%\\{folder}" 1' in batch, f"GCC 未递归构建 {folder}")
    for path in (ROOT / folder).rglob("*"):
        if path.suffix in (".h", ".c"):
            directory = path.parent.relative_to(ROOT).as_posix()
            require(directory in gcc_paths, f"GCC 缺少 include 路径 {directory}")

cproject_path = ROOT / ".cproject"
try:
    cproject = ET.parse(cproject_path).getroot()
except (ET.ParseError, OSError) as exc:
    errors.append(f".cproject 无法解析: {exc}")
else:
    configurations = {
        node.attrib.get("name"): node
        for node in cproject.iter("configuration")
        if node.attrib.get("name") in ("Debug", "Release")
    }
    require(set(configurations) == {"Debug", "Release"},
            ".cproject 必须包含 Debug 和 Release")
    expected_sources = {
        "App", "BSP", "Core", "Drivers", "FreeRTOS", "LWIP",
        "Middlewares/Third_Party/LwIP/src", "ThirdParty/LVGL",
        "ThirdParty/cJSON",
    }
    for name, node in configurations.items():
        entries = {
            e.attrib.get("name") for e in node.iter("entry")
            if e.attrib.get("kind") == "sourcePath"
        }
        for entry in expected_sources:
            require(entry in entries, f"{name} 缺少源目录 {entry}")
        ide_paths = {
            item.get("value", "")
            for option in node.iter("option")
            if option.get("superClass", "").endswith(".c.compiler.option.includepaths")
            for item in option.iter("listOptionValue")
        }
        expected = {"../" + path for path in gcc_paths}
        for path in sorted(expected - ide_paths):
            require(False, f"{name} 缺少 GCC include 路径 {path}")
        for path in sorted(ide_paths - expected):
            require(False, f"{name} 有与 GCC 不一致的 include 路径 {path}")

require((ROOT / "App/Network/Ethernet/eth_mqtt.c").is_file(),
        "缺少手工维护的 MQTT 网络实现")
for name in ("App/Ota/app_ota_transport.c", "App/Gui/gui_page_home.c",
             "App/Gui/gui_page_control.c", "App/Gui/gui_page_alarm.c",
             "App/Gui/gui_page_cloud.c", "App/Gui/gui_page_system.c",
             "BSP/System/bsp_log.c"):
    require((ROOT / name).is_file(), f"缺少已拆分模块 {name}")
require((ROOT / "LWIP/Target/ethernetif.c").is_file(),
        "缺少手工维护的以太网接口")
require((ROOT / "Middlewares/Third_Party/LwIP/src/include/lwip/tcp.h").is_file(),
        "缺少 LwIP TCP 头文件")
opts = read("LWIP/Target/lwipopts.h")
require(re.search(r"^#define\s+MQTT_OUTPUT_RINGBUF_SIZE\s+2048\b", opts, re.M),
        "包含两路 RS485 计数的诊断帧需要 2048 字节 MQTT 输出环形缓冲")
for macro in ("NO_SYS", "LWIP_TCP", "LWIP_MQTT"):
    require(re.search(rf"^#define\s+{macro}\s+1\b", opts, re.M), f"检查 lwipopts.h 的 {macro}")
warnings.append("RMII/LwIP 部分由手工维护；生成后还需复核引脚、时钟、中断及以太网接口差异。")

if errors:
    print("CubeMX 配置检查失败：")
    for error in errors:
        print(f"  - {error}")
    sys.exit(1)

print("CubeMX 配置检查通过：GPIO、外设初始化、源码目录及 Debug/Release/GCC 的 C include 路径。")
for warning in warnings:
    print(f"注意：{warning}")
