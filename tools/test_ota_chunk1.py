# ******************************************************************************
# * @file    test_ota_chunk1.py
# * @brief   分块升级发送端的本地通信测试
# *
# *  - 用成对套接字模拟设备收发，无需连接开发板或读取实际镜像。
# *  - 检查正常确认、校验重发、中断续传和异常回执的处理。
# ******************************************************************************
"""用本地套接字和模拟镜像检查分块发送器，无需连接开发板。"""
import socket
import struct
import unittest
import zlib

from ota_server import BLOCK_SIZE, recv_exact, transfer_connection


def ack(seq, end, status=0):
    return struct.pack("<IIII", 0x4F544134, seq, end, status)


class Chunk1Tests(unittest.TestCase):
    data = bytes((i * 17) & 0xFF for i in range(2 * BLOCK_SIZE + 37))

    def connect(self, offset=0):
        sender, device = socket.socketpair()
        for sock in (sender, device):
            sock.settimeout(2)
            self.addCleanup(sock.close)
        return transfer_connection(sender, self.data, offset), device

    def check_frame(self, device, pos):
        chunk = self.data[pos:pos + BLOCK_SIZE]
        header = struct.pack("<IIIHH", 0x4F544133, pos // BLOCK_SIZE, pos, len(chunk), 0)
        packet = header + chunk
        expected = packet + struct.pack("<I", zlib.crc32(packet))
        self.assertEqual(recv_exact(device, len(expected)), expected)

    def test_frames_ack_and_crc_retry(self):
        progress, device = self.connect()
        for pos in range(0, len(self.data), BLOCK_SIZE):
            end = min(pos + BLOCK_SIZE, len(self.data))
            seq = pos // BLOCK_SIZE
            if end == len(self.data):
                device.sendall(ack(seq, pos, 3))  # Reject the short final block once.
            device.sendall(ack(seq, end))
            self.assertEqual(next(progress), end)
            self.check_frame(device, pos)
            if end == len(self.data):
                self.check_frame(device, pos)
        self.assertEqual(list(progress), [])

    def test_resume_after_partial_ack(self):
        progress, device = self.connect()
        device.sendall(ack(0, BLOCK_SIZE) + ack(1, 2 * BLOCK_SIZE)[:9])
        device.shutdown(socket.SHUT_WR)
        confirmed = next(progress)
        self.assertEqual(confirmed, BLOCK_SIZE)
        with self.assertRaises(ConnectionError):
            next(progress)
        self.check_frame(device, 0)
        self.check_frame(device, BLOCK_SIZE)

        progress, device = self.connect(confirmed)
        device.sendall(ack(1, 2 * BLOCK_SIZE) + ack(2, len(self.data)))
        self.assertEqual(list(progress), [2 * BLOCK_SIZE, len(self.data)])
        self.check_frame(device, BLOCK_SIZE)
        self.check_frame(device, 2 * BLOCK_SIZE)

    def test_invalid_ack_and_retry_limit(self):
        for reply in (bytes(16), ack(1, BLOCK_SIZE), ack(0, 1),
                      ack(0, 0, 5), ack(0, 0, 3) * 3):
            with self.subTest(reply=reply):
                progress, device = self.connect()
                device.sendall(reply)
                with self.assertRaises(RuntimeError):
                    next(progress)


if __name__ == "__main__":
    unittest.main()
