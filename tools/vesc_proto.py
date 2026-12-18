"""Shared VESC TCP-bridge packet helpers (CRC16 / pack / receive)."""
import socket
import struct
import time

DEFAULT_HOST = "kv40.local"
DEFAULT_PORT = 65102


def crc16(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def pack_vesc(payload: bytes) -> bytes:
    c = crc16(payload)
    if len(payload) <= 255:
        return bytes([2, len(payload)]) + payload + struct.pack(">H", c) + bytes([3])
    return bytes([3]) + struct.pack(">H", len(payload)) + payload + struct.pack(">H", c) + bytes([3])


def recv_packet(sock: socket.socket, expected_cmd: int, timeout: float = 5.0) -> bytes:
    sock.settimeout(timeout)
    t_end = time.time() + timeout
    buf = bytearray()
    while time.time() < t_end:
        try:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf.extend(chunk)
        except (TimeoutError, socket.timeout):
            break

        i = 0
        while i < len(buf):
            st = buf[i]
            if st == 2 and i + 5 <= len(buf):
                plen, hdr = buf[i + 1], 2
            elif st == 3 and i + 6 <= len(buf):
                plen, hdr = (buf[i + 1] << 8) | buf[i + 2], 3
            else:
                i += 1
                continue
            flen = hdr + plen + 3
            if 0 < plen <= 4096 and i + flen <= len(buf):
                pl = bytes(buf[i + hdr : i + hdr + plen])
                rx_crc = struct.unpack_from(">H", buf, i + hdr + plen)[0]
                if buf[i + hdr + plen + 2] == 3 and rx_crc == crc16(pl):
                    if pl and pl[0] == expected_cmd:
                        return pl
                    i += flen
                    continue
            i += 1
    raise RuntimeError(f"Timeout waiting for cmd={expected_cmd} (got {len(buf)} bytes)")
