#!/usr/bin/env python3
# ******************************************************************************
# * @file    ota_server.py
# * @brief   向网关发送分块升级镜像
# *
# *  - 逐块发送帧头、数据和校验值，按设备应答推进已确认偏移。
# *  - 连接中断后从已确认位置继续，拒绝错误的回执编号或偏移。
# ******************************************************************************
"""通过独立的 TCP 连接向 STM32 发送分块升级镜像。"""

import argparse
from ipaddress import IPv4Address
import json
import os
import socket
import struct
import sys
from typing import Iterator
import zlib

BLOCK_SIZE = 4096
FRAME_MAGIC = 0x4F544133
ACK_MAGIC = 0x4F544134
MAX_IMAGE_SIZE = 960 * 1024


def recv_exact(conn: socket.socket, size: int) -> bytes:
    result = bytearray()
    while len(result) < size:
        part = conn.recv(size - len(result))
        if not part:
            raise ConnectionError(f"EOF after {len(result)} of {size} bytes")
        result.extend(part)
    return bytes(result)


def transfer_connection(conn: socket.socket, data: bytes, offset: int) -> Iterator[int]:
    """每确认一块就返回下一块的偏移，断线后可从最近一次确认的位置继续。"""
    for pos in range(offset, len(data), BLOCK_SIZE):
        seq = pos // BLOCK_SIZE
        block = data[pos:pos + BLOCK_SIZE]
        header = struct.pack("<IIIHH", FRAME_MAGIC, seq, pos, len(block), 0)
        frame = header + block
        frame += struct.pack("<I", zlib.crc32(frame) & 0xFFFFFFFF)

        for attempt in range(3):
            conn.sendall(frame)
            magic, ack_seq, next_offset, code = struct.unpack("<IIII", recv_exact(conn, 16))
            if magic != ACK_MAGIC or ack_seq != seq:
                raise RuntimeError(f"invalid ACK magic/sequence: {magic:#x}/{ack_seq}")
            if code == 3 and next_offset == pos:
                continue
            if code != 0 or next_offset != pos + len(block):
                raise RuntimeError(f"device ACK code={code}, next={next_offset}")
            yield next_offset
            break
        else:
            raise RuntimeError(f"chunk {seq} CRC retry limit exceeded")


def main() -> int:
    parser = argparse.ArgumentParser(description="STM32 chunk1 OTA sender")
    parser.add_argument("--file", required=True, help="application binary")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("--host", type=IPv4Address, default="192.168.10.1",
                        help="IPv4 address included in the device command")
    parser.add_argument("--bind", help="local listen address (default: --host)")
    parser.add_argument("--cmd-id", type=int, required=True,
                        help="positive command ID, unique for the RK broker")
    args = parser.parse_args()

    if not 1 <= args.cmd_id <= 0x7FFFFFFF or not 1 <= args.port <= 65535:
        parser.error("cmd-id and port must be positive and in range")
    path = os.path.abspath(args.file)
    try:
        with open(path, "rb") as image_file:
            data = image_file.read()
    except OSError as exc:
        print(f"cannot read image: {exc}", file=sys.stderr)
        return 1

    if not 8 <= len(data) <= MAX_IMAGE_SIZE:
        print(f"invalid application image size: {len(data)}", file=sys.stderr)
        return 1
    sp, pc = struct.unpack_from("<II", data)
    if not 0x20000000 <= sp <= 0x20020000 or not (pc & 1) or not (
            0x08010000 <= (pc & ~1) < 0x08010000 + len(data)):
        print("application vector table is invalid", file=sys.stderr)
        return 1

    crc = zlib.crc32(data) & 0xFFFFFFFF
    command = {"cmd_id": args.cmd_id, "cmd": "ota", "proto": "chunk1",
               "host": str(args.host), "port": args.port, "size": len(data),
               "crc": f"0x{crc:08X}"}
    print(f"file: {path}\nsize: {len(data)}\ncrc32: 0x{crc:08X}")

    acknowledged = 0
    reconnects = 0
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind((args.bind or str(args.host), args.port))
        server.listen(2)
        server.settimeout(45)
        print(f"listening on {server.getsockname()}, publish to edge/cmd:")
        print(json.dumps(command, separators=(",", ":")), flush=True)
        while acknowledged < len(data):
            try:
                conn, peer = server.accept()
            except OSError as exc:
                print(f"accept failed: {exc}", file=sys.stderr)
                return 1
            print(f"device connected: {peer[0]}:{peer[1]} from offset {acknowledged}")
            try:
                with conn:
                    conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                    conn.settimeout(6)
                    for end in transfer_connection(conn, data, acknowledged):
                        acknowledged = end
                        print(f"device ACK: {acknowledged}/{len(data)}")
            except OSError as exc:
                reconnects += 1
                print(f"connection interrupted at {acknowledged}: {exc}")
                if reconnects > 2:
                    print("reconnect limit exceeded", file=sys.stderr)
                    return 1
                server.settimeout(8)
            except RuntimeError as exc:
                print(f"transfer failed: {exc}", file=sys.stderr)
                return 1

    print(f"device accepted {acknowledged} bytes; check edge/diag for boot confirmation")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
