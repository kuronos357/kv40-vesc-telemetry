#!/usr/bin/env python3
"""Restore FSESC 4.12 40S1P production battery cutoff (40.0V/36.0V) via AtomS3R TCP bridge."""
import argparse
import pathlib
import socket
import struct
import time

BACKUP_DIR = pathlib.Path(__file__).resolve().parent.parent / "vesc_backups"


def crc16(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= (b << 8)
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def pack_vesc(payload: bytes) -> bytes:
    c = crc16(payload)
    if len(payload) <= 255:
        return bytes([2, len(payload)]) + payload + struct.pack(">H", c) + bytes([3])
    return bytes([3]) + struct.pack(">H", len(payload)) + payload + struct.pack(">H", c) + bytes([3])


def recv_packet(sock, timeout=5.0) -> bytes:
    sock.settimeout(timeout)
    buf = bytearray()
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf.extend(chunk)
        except socket.timeout:
            break
        while len(buf) >= 1 and buf[0] not in (2, 3):
            buf.pop(0)
        if not buf:
            continue
        if buf[0] == 2 and len(buf) >= 2:
            plen, hdr = buf[1], 2
        elif buf[0] == 3 and len(buf) >= 3:
            plen, hdr = (buf[1] << 8) | buf[2], 3
        else:
            continue
        total = hdr + plen + 3
        if len(buf) >= total:
            payload = bytes(buf[hdr : hdr + plen])
            rx_crc = (buf[hdr + plen] << 8) | buf[hdr + plen + 1]
            if buf[hdr + plen + 2] == 3 and rx_crc == crc16(payload):
                return payload
            buf.pop(0)
    raise RuntimeError(f"Failed to receive valid VESC packet (got {len(buf)} bytes)")


def main():
    ap = argparse.ArgumentParser(description="Restore 40S1P cutoff (40.0V/36.0V) on live VESC MCCONF")
    ap.add_argument("--host", default="10.209.102.203", help="AtomS3R IP")
    ap.add_argument("--port", type=int, default=65102, help="VESC TCP bridge port")
    ap.add_argument("--enable-adc", action="store_true", help="Also restore app_to_use=APP_ADC_UART(5)")
    args = ap.parse_args()

    with socket.create_connection((args.host, args.port), timeout=5.0) as s:
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        time.sleep(0.2)

        # Read current MCCONF so any FOC detection results done later are preserved!
        s.sendall(pack_vesc(bytes([14])))
        mc_pkt = recv_packet(s)
        assert mc_pkt[0] == 14
        mc = bytearray(mc_pkt[1:])
        assert struct.unpack_from(">I", mc, 0)[0] == 788332866
        struct.pack_into(">h", mc, 50, 80)   # l_min_vin = 8.0V
        struct.pack_into(">h", mc, 54, 400)  # l_battery_cut_start = 40.0V
        struct.pack_into(">h", mc, 56, 360)  # l_battery_cut_end = 36.0V
        s.sendall(pack_vesc(bytes([13]) + bytes(mc)))
        assert recv_packet(s) == bytes([13])
        time.sleep(0.3)
        s.sendall(pack_vesc(bytes([14])))
        rb = recv_packet(s)
        assert rb[0] == 14 and rb[1:] == bytes(mc)
        print("[OK] MCCONF restored: min_vin=8.0V, cut_start=40.0V, cut_end=36.0V (FOC params preserved)")

        if args.enable_adc:
            s.sendall(pack_vesc(bytes([17])))
            ap_pkt = recv_packet(s)
            assert ap_pkt[0] == 17
            ap_buf = bytearray(ap_pkt[1:])
            assert struct.unpack_from(">I", ap_buf, 0)[0] == 2099347128
            ap_buf[33] = 5  # APP_ADC_UART
            s.sendall(pack_vesc(bytes([16]) + bytes(ap_buf)))
            assert recv_packet(s) == bytes([16])
            time.sleep(0.3)
            s.sendall(pack_vesc(bytes([17])))
            ap_rb = recv_packet(s)
            assert ap_rb[0] == 17 and ap_rb[1:] == bytes(ap_buf)
            print("[OK] APPCONF restored: app_to_use=5 (APP_ADC_UART)")


if __name__ == "__main__":
    main()
