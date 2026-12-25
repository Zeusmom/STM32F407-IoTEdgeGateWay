"""Run on a host with Python and GCC. No board, network or credentials needed."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    for name in ('app_config.h', 'FreeRTOS.h', 'task.h', 'main.h', 'bsp_uart.h',
                 'lwip/apps/mqtt.h', 'lwip/inet.h'):
        header = work / name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.touch()
    exe = work / 'eth_test.exe'
    subprocess.run(['gcc', '-std=c11', '-I', tmp, '-IApp/Storage', '-IApp/Core',
                    '-IApp/Cloud', '-IBSP/Storage', '-IThirdParty/cJSON',
                    'tools/test_eth_cache.c', 'ThirdParty/cJSON/cJSON.c', '-lm',
                    '-o', exe], cwd=root, check=True)
    subprocess.run([exe], check=True)
