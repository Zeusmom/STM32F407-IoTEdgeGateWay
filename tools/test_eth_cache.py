"""使用本机 Python 和 GCC 测试设备与网络模块，无需开发板。"""
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    # 使用示例配置，避免读取现场账号。
    shutil.copyfile(root/'App/Config/app_config.h', work/'app_config.h')
    shutil.copyfile(root/'App/Config/app_secrets.example.h', work/'app_secrets.h')
    for name in ('FreeRTOS.h', 'task.h', 'main.h', 'queue.h', 'bsp_gpio.h',
                 'lwip/stats.h', 'lwip/apps/mqtt_opts.h', 'lwip/err.h',
                 'lwip/ip_addr.h', 'lwip/prot/iana.h', 'lwip/inet.h',
                 'lwip/udp.h', 'lwip/pbuf.h', 'lwip/ip4_addr.h'):
        header = work / name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.touch()
    for test in ('eth_cache', 'sntp', 'devices', 'log'):
        exe = work / (test+'.exe')
        subprocess.run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I', tmp, '-IApp/Storage', '-IApp/Core', '-IApp/Ota',
                        '-IApp/Device', '-IApp/Health', '-IApp/Diagnostics', '-IApp/Time',
                        '-IApp/Network/Ethernet', '-IApp/Config', '-IBSP/System',
                        '-IMiddlewares/Third_Party/LwIP/src/include',
                        '-IApp/Cloud', '-IBSP/Storage', '-IThirdParty/cJSON',
                        f'tools/test_{test}.c',
                        *(['App/Storage/app_offline.c', 'ThirdParty/cJSON/cJSON.c']
                          if test == 'eth_cache' else []), '-lm',
                        '-o', exe], cwd=root, check=True)
        subprocess.run([exe], check=True)
