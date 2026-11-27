#!/usr/bin/env python3
"""
FSESC 4.12 (HW 410 / DRV8302) safe low-current FOC parameter & Hall sensor detector over TCP bridge.
Avoids COMM_DETECT_APPLY_ALL_FOC (which temporarily raises l_current_max to no_hw_limits max)
and instead uses bounded individual detection commands (<= 7.5 A peak).
"""
import argparse
import json
from pathlib import Path
import socket
import struct
import time

COMM_FW_VERSION = 0
COMM_GET_VALUES = 4
COMM_SET_MCCONF = 13
COMM_GET_MCCONF = 14
COMM_DETECT_MOTOR_R_L = 25
COMM_DETECT_HALL_FOC = 28
COMM_DETECT_MOTOR_FLUX_LINKAGE_OPENLOOP = 57


def crc16(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def pack_vesc(payload: bytes) -> bytes:
    n = len(payload)
    if n <= 255:
        hdr = bytes([2, n])
    else:
        hdr = bytes([3, (n >> 8) & 0xFF, n & 0xFF])
    return hdr + payload + struct.pack(">H", crc16(payload)) + bytes([3])


def recv_packet(sock: socket.socket, expected_cmd: int, timeout: float = 25.0) -> bytes:
    sock.settimeout(timeout)
    t_end = time.time() + timeout
    buf = bytearray()
    while time.time() < t_end:
        try:
            chunk = sock.recv(1024)
            if not chunk:
                break
            buf.extend(chunk)
        except TimeoutError:
            break

        # Scan buffer for valid VESC frame matching expected_cmd
        i = 0
        while i < len(buf):
            st = buf[i]
            if st == 2 and i + 5 <= len(buf):
                plen = buf[i + 1]
                flen = 2 + plen + 3
                if i + flen <= len(buf):
                    pl = bytes(buf[i + 2 : i + 2 + plen])
                    crc_rx = struct.unpack_from(">H", buf, i + 2 + plen)[0]
                    etx = buf[i + 2 + plen + 2]
                    if etx == 3 and crc16(pl) == crc_rx:
                        if len(pl) > 0 and pl[0] == expected_cmd:
                            return pl
                        i += flen
                        continue
            elif st == 3 and i + 6 <= len(buf):
                plen = (buf[i + 1] << 8) | buf[i + 2]
                flen = 3 + plen + 3
                if 0 < plen <= 4096 and i + flen <= len(buf):
                    pl = bytes(buf[i + 3 : i + 3 + plen])
                    crc_rx = struct.unpack_from(">H", buf, i + 3 + plen)[0]
                    etx = buf[i + 3 + plen + 2]
                    if etx == 3 and crc16(pl) == crc_rx:
                        if len(pl) > 0 and pl[0] == expected_cmd:
                            return pl
                        i += flen
                        continue
            i += 1
    raise RuntimeError(f"Timeout waiting for cmd={expected_cmd}, rx_len={len(buf)} hex={buf[:64].hex()}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="10.209.102.203")
    ap.add_argument("--port", type=int, default=65102)
    ap.add_argument("--test-current", type=float, default=5.5, help="Safe openloop/hall detection current [A]")
    ap.add_argument("--rl-max-current", type=float, default=14.0, help="Temp l_current_max so R/L peak <= half (7.0A)")
    ap.add_argument("--duty", type=float, default=0.30)
    ap.add_argument("--erpm-per-sec", type=float, default=1200.0)
    default_out = str(Path(__file__).resolve().parent.parent / "vesc_backups" / "detected_leafbike_foc.json")
    ap.add_argument("--out-json", default=default_out)
    args = ap.parse_args()

    with socket.create_connection((args.host, args.port), timeout=4.0) as s:
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        time.sleep(0.15)
        s.settimeout(0.1)
        try:
            s.recv(2048)
        except Exception:
            pass

        # 0. Check FW & HW & Voltage
        s.sendall(pack_vesc(bytes([COMM_FW_VERSION])))
        fw_pl = recv_packet(s, COMM_FW_VERSION, timeout=4.0)
        fw_maj, fw_min = fw_pl[1], fw_pl[2]
        hw_name = fw_pl[3:].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
        print(f"[0] VESC FW={fw_maj}.{fw_min:02d}, HW='{hw_name}'")

        s.sendall(pack_vesc(bytes([COMM_GET_VALUES])))
        val_pl = recv_packet(s, COMM_GET_VALUES, timeout=4.0)
        duty, erpm, v_in = struct.unpack_from(">hih", val_pl, 21)
        fault = val_pl[53] if len(val_pl) > 53 else 0
        print(f"[0] Live V_in={v_in/10.0:.1f}V, ERPM={erpm}, Fault={fault}")
        if v_in / 10.0 < 41.0:
            raise RuntimeError(f"V_in={v_in/10.0:.1f}V is too close to 40V cutoff for spin detection")

        # 1. Read current MCCONF and temporarily cap l_current_max = rl_max_current (14A -> <=7A R/L pulses)
        s.sendall(pack_vesc(bytes([COMM_GET_MCCONF])))
        mc_pl = recv_packet(s, COMM_GET_MCCONF, timeout=6.0)
        mcconf_orig = bytearray(mc_pl[1:])
        sig = struct.unpack_from(">I", mcconf_orig, 0)[0]
        orig_l_curr = struct.unpack_from(">f", mcconf_orig, 8)[0]
        print(f"[1] Read MCCONF len={len(mcconf_orig)}, sig={sig}, orig l_current_max={orig_l_curr:.1f}A")

        mcconf_safe = bytearray(mcconf_orig)
        struct.pack_into(">f", mcconf_safe, 8, float(args.rl_max_current))
        s.sendall(pack_vesc(bytes([COMM_SET_MCCONF]) + bytes(mcconf_safe)))
        ack = recv_packet(s, COMM_SET_MCCONF, timeout=5.0)
        print(f"[1] Temporarily set l_current_max={args.rl_max_current:.1f}A (R/L pulse cap <= {args.rl_max_current/2:.1f}A), ack={len(ack)}")
        time.sleep(0.4)

        try:
            # 2. Measure R & L
            print("[2] Running COMM_DETECT_MOTOR_R_L ...")
            s.sendall(pack_vesc(bytes([COMM_DETECT_MOTOR_R_L])))
            rl_pl = recv_packet(s, COMM_DETECT_MOTOR_R_L, timeout=25.0)
            r_raw, l_raw, ldlq_raw = struct.unpack_from(">iii", rl_pl, 1)
            r_ohm = r_raw / 1e6
            # In VESC commands.c: l is in uH scaled by 1e3 -> l_uH = l_raw / 1e3, l_H = l_uH * 1e-6
            l_uh = l_raw / 1e3
            ldlq_uh = ldlq_raw / 1e3
            l_h = l_uh * 1e-6
            ldlq_h = ldlq_uh * 1e-6
            print(f"[2] R = {r_ohm*1000:.3f} mOhm (raw={r_raw}), L = {l_uh:.2f} uH (raw={l_raw}), Ld-Lq = {ldlq_uh:.2f} uH")
            if r_ohm <= 0.001 or l_uh <= 1.0:
                raise RuntimeError(f"Invalid R/L detection result: R={r_ohm}, L_uH={l_uh}")

            time.sleep(0.8)

            # 3. Measure Flux Linkage (Openloop)
            print(f"[3] Running COMM_DETECT_MOTOR_FLUX_LINKAGE_OPENLOOP (I={args.test_current}A, duty={args.duty}, erpm/s={args.erpm_per_sec}) ...")
            fl_req = struct.pack(
                ">Biiiii",
                COMM_DETECT_MOTOR_FLUX_LINKAGE_OPENLOOP,
                int(round(args.test_current * 1e3)),
                int(round(args.erpm_per_sec * 1e3)),
                int(round(args.duty * 1e3)),
                int(round(r_ohm * 1e6)),
                int(round(l_h * 1e8)),
            )
            s.sendall(pack_vesc(fl_req))
            fl_pl = recv_packet(s, COMM_DETECT_MOTOR_FLUX_LINKAGE_OPENLOOP, timeout=30.0)
            lam_raw, enc_off_raw, enc_rat_raw, enc_inv = struct.unpack_from(">iiiB", fl_pl, 1)
            flux_wb = lam_raw / 1e7
            print(f"[3] Flux Linkage = {flux_wb*1000:.3f} mWb ({flux_wb:.6f} Wb, raw={lam_raw})")

            time.sleep(1.5)

            # 4. Measure Hall Sensor Table
            print(f"[4] Running COMM_DETECT_HALL_FOC (I={args.test_current}A) ...")
            hall_req = struct.pack(">Bi", COMM_DETECT_HALL_FOC, int(round(args.test_current * 1e3)))
            s.sendall(pack_vesc(hall_req))
            hall_pl = recv_packet(s, COMM_DETECT_HALL_FOC, timeout=30.0)
            hall_table = list(hall_pl[1:9])
            hall_err = hall_pl[9]
            print(f"[4] Hall Table = {hall_table}, status={'OK (0)' if hall_err == 0 else f'ERR ({hall_err})'}")

            result = {
                "hw": hw_name,
                "fw": f"{fw_maj}.{fw_min:02d}",
                "r_ohm": r_ohm,
                "l_h": l_h,
                "ld_lq_diff_h": ldlq_h,
                "flux_linkage_wb": flux_wb,
                "hall_table": hall_table,
                "hall_res_err": hall_err,
            }
            with open(args.out_json, "w") as fp:
                json.dump(result, fp, indent=2)
            print(f"[DONE] Saved detection results to {args.out_json}")

        finally:
            # Always restore original l_current_max before exiting
            s.sendall(pack_vesc(bytes([COMM_SET_MCCONF]) + bytes(mcconf_orig)))
            recv_packet(s, COMM_SET_MCCONF, timeout=5.0)
            print(f"[CLEANUP] Restored original MCCONF (l_current_max={orig_l_curr:.1f}A)")


if __name__ == "__main__":
    main()
