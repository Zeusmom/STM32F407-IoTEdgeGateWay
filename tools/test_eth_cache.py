"""Run on a host with Python and GCC. No board, network or credentials needed."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    for name in ('app_config.h', 'FreeRTOS.h', 'task.h', 'main.h', 'bsp_uart.h',
                 'bsp_gpio.h', 'lwip/stats.h', 'lwip/apps/mqtt.h', 'lwip/inet.h',
                 'stm32f4xx.h', 'lwip.h', 'lwip/udp.h', 'lwip/pbuf.h','lwip/ip4_addr.h'):
        header = work / name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.touch()
    for test in ('eth_cache', 'sntp'):
        exe = work / (test+'.exe')
        subprocess.run(['gcc', '-std=c11', '-Werror=implicit-function-declaration',
                        '-I', tmp, '-IApp/Storage', '-IApp/Core', '-IApp/Ota',
                        '-IApp/Cloud', '-IBSP/Storage', '-IThirdParty/cJSON',
                        f'tools/test_{test}.c', 'ThirdParty/cJSON/cJSON.c', '-lm',
                        '-o', exe], cwd=root, check=True)
        subprocess.run([exe], check=True)
