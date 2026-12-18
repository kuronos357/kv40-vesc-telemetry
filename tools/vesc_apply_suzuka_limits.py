#!/usr/bin/env python3
"""
Apply and verify Ene-1 KV-40 Suzuka limits on Flipsky FSESC 4.12 (FW 6.06) via AtomS3R TCP bridge.

Safety guarantees:
- Dry-run by default: requires --apply to write to VESC.
- Read-modify-write on live MCCONF/APPCONF: preserves detected FOC R/L/Flux, Hall table,
  direction inversion, and ADC throttle voltage calibration (voltage_start/end/center).
- Verifies exact FW 6.06 signatures (MCCONF=788332866, APPCONF=2099347128) and buffer lengths
  (483 / 278 bytes) before touching any byte.
- Saves timestamped pre-write backups to vesc_backups/ and verifies byte-exact readback.
"""
import argparse
import datetime
import pathlib
import socket
import struct
import time

BACKUP_DIR = pathlib.Path(__file__).resolve().parent.parent / "vesc_backups"

COMM_FW_VERSION = 0
COMM_GET_VALUES = 4
COMM_SET_MCCONF = 13
COMM_GET_MCCONF = 14
COMM_SET_APPCONF = 16
COMM_GET_APPCONF = 17

MCCONF_SIG = 788332866
MCCONF_LEN = 483
APPCONF_SIG = 2099347128
APPCONF_LEN = 278

# Verified FW 6.06 binary field specs: (offset, struct_fmt, scale, unit)
MC_FIELDS = {
    "l_current_max":       (8,  ">f", 1.0,  "A"),
    "l_current_min":       (12, ">f", 1.0,  "A"),
    "l_in_current_max":    (16, ">f", 1.0,  "A"),
    "l_in_current_min":    (20, ">f", 1.0,  "A"),
    "l_abs_current_max":   (28, ">f", 1.0,  "A"),
    "l_max_erpm":          (36, ">f", 1.0,  "ERPM"),
    "l_min_vin":           (50, ">h", 10.0, "V"),
    "l_max_vin":           (52, ">h", 10.0, "V"),
    "l_battery_cut_start": (54, ">h", 10.0, "V"),
    "l_battery_cut_end":   (56, ">h", 10.0, "V"),
    "l_temp_fet_start":    (63, "B",  1.0,  "C"),
    "l_temp_fet_end":      (64, "B",  1.0,  "C"),
    "l_max_duty":          (71, ">h", 1e4,  ""),
}

APP_ADC_FIELDS = {
    "adc.throttle_exp":    (114, ">f", 1.0, ""),
    "adc.ramp_time_pos":   (123, ">f", 1.0, "s"),
    "adc.ramp_time_neg":   (127, ">f", 1.0, "s"),
}

PROFILES = {
    "race": {
        "mc": {
            "l_current_max":       30.0,
            "l_current_min":       0.0,
            "l_in_current_max":    4.8,
            "l_in_current_min":    0.0,
            "l_abs_current_max":   60.0,
            "l_max_erpm":          18000.0,
            "l_min_vin":           8.0,
            "l_max_vin":           57.5,
            "l_battery_cut_start": 35.0,
            "l_battery_cut_end":   31.0,
            "l_temp_fet_start":    75,
            "l_temp_fet_end":      90,
            "l_max_duty":          0.95,
        },
        "app": {
            "adc.throttle_exp":    0.3,
            "adc.ramp_time_pos":   0.5,
            "adc.ramp_time_neg":   0.1,
        },
    },
    "practice": {
        "mc": {
            "l_current_max":       30.0,
            "l_current_min":       0.0,
            "l_in_current_max":    4.8,
            "l_in_current_min":    0.0,
            "l_abs_current_max":   60.0,
            "l_max_erpm":          18000.0,
            "l_min_vin":           8.0,
            "l_max_vin":           57.5,
            "l_battery_cut_start": 32.0,
            "l_battery_cut_end":   28.0,
            "l_temp_fet_start":    75,
            "l_temp_fet_end":      90,
            "l_max_duty":          0.95,
        },
        "app": {
            "adc.throttle_exp":    0.3,
            "adc.ramp_time_pos":   0.5,
            "adc.ramp_time_neg":   0.1,
        },
    },
}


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
        except socket.timeout:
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


def unpack_field(buf: bytes, spec: tuple) -> float:
    off, fmt, scale, _ = spec
    raw = struct.unpack_from(fmt, buf, off)[0]
    return raw / scale if scale != 1.0 else float(raw)


def pack_field(buf: bytearray, spec: tuple, value: float) -> None:
    off, fmt, scale, _ = spec
    if fmt in (">h", "B"):
        raw = int(round(value * scale))
        struct.pack_into(fmt, buf, off, raw)
    elif fmt == ">f":
        struct.pack_into(fmt, buf, off, float(value * scale))
    else:
        raise ValueError(f"Unsupported fmt: {fmt}")


def patch_buffer(orig: bytes, field_specs: dict, targets: dict, expected_sig: int, expected_len: int) -> tuple:
    if len(orig) != expected_len:
        raise RuntimeError(f"Unexpected buffer length: {len(orig)} != {expected_len}")
    sig = struct.unpack_from(">I", orig, 0)[0]
    if sig != expected_sig:
        raise RuntimeError(f"Unexpected signature: {sig} != {expected_sig} (FW mismatch?)")
    new_buf = bytearray(orig)
    rows = []
    for name, target in targets.items():
        spec = field_specs[name]
        old_val = unpack_field(orig, spec)
        pack_field(new_buf, spec, target)
        new_val = unpack_field(new_buf, spec)
        rows.append((name, old_val, new_val, spec[3], abs(old_val - new_val) > 1e-6))
    return bytes(new_buf), rows


def validate_targets(mc_targets: dict, app_targets: dict) -> None:
    if mc_targets["l_in_current_min"] != 0.0:
        raise ValueError("l_in_current_min must remain 0.0 A (Ene-1 regen prohibition)")
    if mc_targets["l_current_min"] > 0.0:
        raise ValueError("l_current_min must be <= 0.0 A")
    if mc_targets["l_in_current_max"] > 5.0:
        raise ValueError("l_in_current_max > 5.0 A risks tripping the 5 A breaker")
    if mc_targets["l_max_vin"] > 58.0:
        raise ValueError("l_max_vin > 58.0 V is unsafe for 60 V DRV8302")
    if mc_targets["l_battery_cut_end"] >= mc_targets["l_battery_cut_start"]:
        raise ValueError("l_battery_cut_end must be strictly below l_battery_cut_start")
    if mc_targets["l_temp_fet_end"] <= mc_targets["l_temp_fet_start"]:
        raise ValueError("l_temp_fet_end must exceed l_temp_fet_start")
    if app_targets["adc.ramp_time_neg"] > 0.25:
        raise ValueError("adc.ramp_time_neg > 0.25 s delays throttle cutoff (Reg Art. 1(10))")


def print_diff_table(title: str, rows: list) -> None:
    print(f"\n=== {title} ===")
    print(f"  {'Field':24s} {'Current':>12s} -> {'Target':>12s}  Status")
    for name, old_v, new_v, unit, changed in rows:
        mark = "CHANGE" if changed else "keep"
        u = f" {unit}" if unit else ""
        print(f"  {name:24s} {old_v:10.3g}{u:5s} -> {new_v:10.3g}{u:5s}  [{mark}]")


def run_self_test(mc_targets: dict, app_targets: dict) -> None:
    mc_path = BACKUP_DIR / "mcconf_40s1p_motor30A.bin"
    ap_path = BACKUP_DIR / "appconf_after_zero_1.35V.bin"
    mc_orig = mc_path.read_bytes()
    ap_orig = ap_path.read_bytes()

    mc_new, mc_rows = patch_buffer(mc_orig, MC_FIELDS, mc_targets, MCCONF_SIG, MCCONF_LEN)
    ap_new, ap_rows = patch_buffer(ap_orig, APP_ADC_FIELDS, app_targets, APPCONF_SIG, APPCONF_LEN)

    # Assert bytes outside patched fields (including FOC/Hall/ADC calibration) are 100% untouched
    mc_allowed = set()
    for name in mc_targets:
        off, fmt, _, _ = MC_FIELDS[name]
        mc_allowed.update(range(off, off + struct.calcsize(fmt)))
    mc_untouched_diffs = [i for i in range(len(mc_orig)) if i not in mc_allowed and mc_orig[i] != mc_new[i]]
    assert not mc_untouched_diffs, f"Unexpected MCCONF byte changes at {mc_untouched_diffs}"

    ap_allowed = set()
    for name in app_targets:
        off, fmt, _, _ = APP_ADC_FIELDS[name]
        ap_allowed.update(range(off, off + struct.calcsize(fmt)))
    ap_untouched_diffs = [i for i in range(len(ap_orig)) if i not in ap_allowed and ap_orig[i] != ap_new[i]]
    assert not ap_untouched_diffs, f"Unexpected APPCONF byte changes at {ap_untouched_diffs}"

    # Verify ADC throttle calibration preserved
    assert struct.unpack_from(">h", ap_new, 95)[0] == 1350, "ADC voltage_start corrupted!"
    assert struct.unpack_from(">h", ap_new, 103)[0] == 2175, "ADC voltage_center corrupted!"

    print_diff_table("SELF-TEST MCCONF (vs mcconf_40s1p_motor30A.bin)", mc_rows)
    print_diff_table("SELF-TEST APPCONF (vs appconf_after_zero_1.35V.bin)", ap_rows)
    print("\n[OK] Self-test passed: exact offsets verified, FOC/Hall & ADC calibration preserved.")


def main():
    ap = argparse.ArgumentParser(description="Apply/verify KV-40 Suzuka VESC limits over TCP bridge")
    ap.add_argument("--host", default="10.209.102.203", help="AtomS3R IP")
    ap.add_argument("--port", type=int, default=65102, help="VESC TCP bridge port")
    ap.add_argument("--profile", choices=sorted(PROFILES.keys()), default="race",
                    help="race: BK-3MCD 40S1P (cut 35/31V); practice: 2.0 Ohm pack (cut 32/28V)")
    ap.add_argument("--include-adc", action="store_true",
                    help="Also patch APPCONF ADC ramp_time_pos/neg and throttle_exp")
    ap.add_argument("--apply", action="store_true",
                    help="Actually write to VESC (omit for safe dry-run diff)")
    ap.add_argument("--self-test", action="store_true",
                    help="Offline verification against local vesc_backups/*.bin without connecting")

    # Optional numeric overrides
    ap.add_argument("--in-curr", type=float, help="Override l_in_current_max [A]")
    ap.add_argument("--motor-curr", type=float, help="Override l_current_max [A]")
    ap.add_argument("--cut-start", type=float, help="Override l_battery_cut_start [V]")
    ap.add_argument("--cut-end", type=float, help="Override l_battery_cut_end [V]")
    ap.add_argument("--max-erpm", type=float, help="Override l_max_erpm [ERPM]")
    ap.add_argument("--fet-start", type=int, help="Override l_temp_fet_start [C]")
    ap.add_argument("--fet-end", type=int, help="Override l_temp_fet_end [C]")
    ap.add_argument("--ramp-pos", type=float, help="Override app_adc_conf.ramp_time_pos [s]")
    ap.add_argument("--ramp-neg", type=float, help="Override app_adc_conf.ramp_time_neg [s]")
    ap.add_argument("--throttle-exp", type=float, help="Override app_adc_conf.throttle_exp")
    args = ap.parse_args()

    mc_targets = dict(PROFILES[args.profile]["mc"])
    app_targets = dict(PROFILES[args.profile]["app"])
    if args.in_curr is not None:
        mc_targets["l_in_current_max"] = args.in_curr
    if args.motor_curr is not None:
        mc_targets["l_current_max"] = args.motor_curr
    if args.cut_start is not None:
        mc_targets["l_battery_cut_start"] = args.cut_start
    if args.cut_end is not None:
        mc_targets["l_battery_cut_end"] = args.cut_end
    if args.max_erpm is not None:
        mc_targets["l_max_erpm"] = args.max_erpm
    if args.fet_start is not None:
        mc_targets["l_temp_fet_start"] = args.fet_start
    if args.fet_end is not None:
        mc_targets["l_temp_fet_end"] = args.fet_end
    if args.ramp_pos is not None:
        app_targets["adc.ramp_time_pos"] = args.ramp_pos
    if args.ramp_neg is not None:
        app_targets["adc.ramp_time_neg"] = args.ramp_neg
    if args.throttle_exp is not None:
        app_targets["adc.throttle_exp"] = args.throttle_exp

    validate_targets(mc_targets, app_targets)

    if args.self_test:
        run_self_test(mc_targets, app_targets)
        return

    with socket.create_connection((args.host, args.port), timeout=5.0) as s:
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        time.sleep(0.2)

        s.sendall(pack_vesc(bytes([COMM_FW_VERSION])))
        fw_pl = recv_packet(s, COMM_FW_VERSION)
        hw_name = fw_pl[3:].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
        print(f"[INFO] Connected: FW={fw_pl[1]}.{fw_pl[2]:02d}, HW='{hw_name}'")

        s.sendall(pack_vesc(bytes([COMM_GET_VALUES])))
        val_pl = recv_packet(s, COMM_GET_VALUES)
        _, erpm, v_in_raw = struct.unpack_from(">hih", val_pl, 21)
        print(f"[INFO] Live V_in={v_in_raw / 10.0:.1f} V, ERPM={erpm}")
        if args.apply and abs(erpm) > 50:
            raise RuntimeError(f"Refusing to write while motor is spinning (ERPM={erpm})")

        s.sendall(pack_vesc(bytes([COMM_GET_MCCONF])))
        mc_orig = recv_packet(s, COMM_GET_MCCONF)[1:]
        mc_new, mc_rows = patch_buffer(mc_orig, MC_FIELDS, mc_targets, MCCONF_SIG, MCCONF_LEN)
        print_diff_table(f"MCCONF ({args.profile})", mc_rows)

        ap_orig = ap_new = None
        if args.include_adc:
            s.sendall(pack_vesc(bytes([COMM_GET_APPCONF])))
            ap_orig = recv_packet(s, COMM_GET_APPCONF)[1:]
            ap_new, ap_rows = patch_buffer(ap_orig, APP_ADC_FIELDS, app_targets, APPCONF_SIG, APPCONF_LEN)
            print_diff_table(f"APPCONF ADC ({args.profile})", ap_rows)

        if not args.apply:
            print("\n[DRY-RUN] No changes written. Re-run with --apply to write and verify.")
            return

        ts = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
        BACKUP_DIR.mkdir(parents=True, exist_ok=True)
        mc_bak = BACKUP_DIR / f"mcconf_before_suzuka_{ts}.bin"
        mc_bak.write_bytes(mc_orig)
        print(f"\n[BACKUP] Saved live MCCONF -> {mc_bak}")

        s.sendall(pack_vesc(bytes([COMM_SET_MCCONF]) + mc_new))
        recv_packet(s, COMM_SET_MCCONF)
        time.sleep(0.3)
        s.sendall(pack_vesc(bytes([COMM_GET_MCCONF])))
        mc_rb = recv_packet(s, COMM_GET_MCCONF)[1:]
        if mc_rb != mc_new:
            raise RuntimeError("MCCONF readback mismatch after write!")
        print("[OK] MCCONF written and byte-exact readback verified.")

        if args.include_adc and ap_orig is not None and ap_new is not None:
            ap_bak = BACKUP_DIR / f"appconf_before_suzuka_{ts}.bin"
            ap_bak.write_bytes(ap_orig)
            print(f"[BACKUP] Saved live APPCONF -> {ap_bak}")

            s.sendall(pack_vesc(bytes([COMM_SET_APPCONF]) + ap_new))
            recv_packet(s, COMM_SET_APPCONF)
            time.sleep(0.3)
            s.sendall(pack_vesc(bytes([COMM_GET_APPCONF])))
            ap_rb = recv_packet(s, COMM_GET_APPCONF)[1:]
            if ap_rb != ap_new:
                raise RuntimeError("APPCONF readback mismatch after write!")
            print("[OK] APPCONF written and byte-exact readback verified.")


if __name__ == "__main__":
    main()
