#!/usr/bin/env python3
r"""
OTA 固件服务器：等待 ESP8266 连接，然后发送应用 bin。

用法：
  python tools\ota_server.py --port 9000 --file .codebuddy\build_out\IoTEdgeGateway.bin

启动后会打印：
  size=... crc=0x...
  {"cmd":"ota","host":"192.168.1.10","port":9000,"size":...,"crc":"0x..."}

把最后一行 JSON 贴到巴法云 DEMOTEST 的发送框即可。
"""

import argparse
import json
import os
import socket
import sys
import zlib


def main() -> int:
    parser = argparse.ArgumentParser(description="OTA firmware TCP server")
    parser.add_argument("--file", default=r".codebuddy\build_out\IoTEdgeGateway.bin",
                        help="application bin path")
    parser.add_argument("--port", type=int, default=9000, help="listen port")
    parser.add_argument("--host", default="192.168.1.10",
                        help="PC IPv4 written into the OTA command")
    args = parser.parse_args()

    path = os.path.abspath(args.file)
    if not os.path.isfile(path):
        print(f"file not found: {path}", file=sys.stderr)
        return 1

    with open(path, "rb") as f:
        data = f.read()

    size = len(data)
    crc = zlib.crc32(data) & 0xFFFFFFFF

    print(f"file : {path}")
    print(f"size : {size}")
    print(f"crc  : 0x{crc:08X}")
    cmd = {
        "cmd": "ota",
        "host": args.host,
        "port": args.port,
        "size": size,
        "crc": f"0x{crc:08X}",
    }
    print("command:")
    print(json.dumps(cmd, separators=(",", ":")))
    print()
    print(f"listening on 0.0.0.0:{args.port}, waiting for ESP8266...")

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", args.port))
    srv.listen(1)

    conn, addr = srv.accept()
    print(f"connected: {addr[0]}:{addr[1]}, sending {size} bytes...")
    try:
        conn.sendall(data)
        print("send done")
    finally:
        conn.close()
        srv.close()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
