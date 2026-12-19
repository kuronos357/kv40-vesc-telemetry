param(
    [string]$Port = "",
    [int]$MonitorSeconds = 12
)

$ErrorActionPreference = "Stop"

$RootDir     = Split-Path -Parent $PSScriptRoot
$FirmwareDir = Join-Path $RootDir "firmware"
$PioExe      = Join-Path $env:USERPROFILE ".platformio\penv\Scripts\pio.exe"

if (-not (Test-Path $PioExe)) {
    throw "PlatformIO CLI が見つかりません: $PioExe"
}

if ([string]::IsNullOrWhiteSpace($Port)) {
    Write-Host "[1/3] ESP32-S3 (M5AtomS3R) の COM ポートを自動検出中..." -ForegroundColor Yellow
    $detectPy = @'
import sys
import serial.tools.list_ports

ports = list(serial.tools.list_ports.comports())
non_bt = [p for p in ports if "BTHENUM" not in (p.hwid or "").upper()]
esp = [p for p in non_bt if "303A" in (p.hwid or "").upper() or "USB" in (p.description or "").upper() or "JTAG" in (p.description or "").upper()]
target = esp[0] if esp else (non_bt[0] if non_bt else None)
if target:
    print(f"{target.device}|{target.description}|{target.hwid}")
else:
    sys.exit(1)
'@
    $detected = $detectPy | & python - 2>$null
    if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($detected)) {
        throw "接続中の ESP32-S3 COM ポートが見つかりません。USBケーブルを確認するか -Port COM3 のように指定してください。"
    }
    $parts = $detected.Trim().Split("|")
    $Port = $parts[0]
    Write-Host "検出ポート: $Port ($($parts[1]))" -ForegroundColor Green
} else {
    Write-Host "[1/3] 指定ポートを使用します: $Port" -ForegroundColor Green
}

Write-Host "[2/3] ファームウェアをビルド＆書き込み中 ($Port)..." -ForegroundColor Yellow
& $PioExe run -d $FirmwareDir -t upload --upload-port $Port
if ($LASTEXITCODE -ne 0) {
    throw "ファームウェアの書き込みに失敗しました。"
}

Write-Host "[3/3] DTR/RTS 非操作モードでシリアルを ${MonitorSeconds}秒監視し、[IMU]/[CAM]/[WiFi]/[DIAG] を確認します..." -ForegroundColor Yellow
$monitorPy = @"
import sys
import time
import serial

port = sys.argv[1]
duration = float(sys.argv[2])

ser = None
for _ in range(25):
    try:
        # ESP32-S3 Native USB CDC がダウンロードモードに入らないよう dtr/rts は絶対に変更しない
        ser = serial.Serial(port, 115200, timeout=0.2)
        break
    except Exception:
        time.sleep(0.25)

if ser is None:
    print(f"ERROR: Could not open {port} after upload", file=sys.stderr)
    sys.exit(1)

key_lines = {}
deadline = time.time() + duration
try:
    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip()
        if line:
            print(line, flush=True)
            for tag in ("[IMU]", "[CAM]", "[WiFi]", "[DIAG]"):
                if tag in line:
                    key_lines[tag] = line
finally:
    ser.close()

print("\n=== 実機診断サマリ ===")
for tag in ("[IMU]", "[CAM]", "[WiFi]", "[DIAG]"):
    print(f"{tag:7s}: {key_lines.get(tag, '(未受信)')}")
"@

$monitorPy | & python - $Port $MonitorSeconds
