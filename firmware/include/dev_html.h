#pragma once
#include <pgmspace.h>

// 同一LAN (STA IP / kv40.local) 既定: KV-40 開発者モードUI (最スリム構成)
// ライブ操作・テスト駆動・R_pack実測・40S1Pプリセット・G8校正・ブレーカ適用・Wi-Fi/NVS・ログ・LAN OTA
static const char DEV_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ja">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta name="apple-mobile-web-app-title" content="KV-40 DEV">
<meta name="theme-color" content="#0b0f14">
<link rel="icon" type="image/png" href="/icon-dev.png">
<link rel="apple-touch-icon" href="/icon-dev.png">
<link rel="manifest" href="/manifest-dev.json">
<title>KV-40 開発者モード</title>
<style>
:root{
  --bg:#0b0f14; --panel:#131a24; --panel2:#0f151e; --border:#233042;
  --text:#e6edf5; --muted:#7f93ad;
  --ok:#22c55e; --warn:#f59e0b; --err:#ef4444; --accent:#38bdf8; --purple:#a78bfa; --eva:#ff9800;
}
*{box-sizing:border-box;margin:0;padding:0;}
body{background:var(--bg);color:var(--text);font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;font-size:13px;line-height:1.4;}
header{position:sticky;top:0;z-index:40;background:rgba(11,15,20,.95);backdrop-filter:blur(6px);border-bottom:1px solid var(--border);padding:calc(8px + env(safe-area-inset-top,0px)) calc(12px + env(safe-area-inset-right,0px)) 8px calc(12px + env(safe-area-inset-left,0px));display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:8px;}
.brand{display:flex;align-items:center;gap:8px;}
.brand h1{font-size:15px;color:var(--accent);letter-spacing:.3px;}
.badge{font-family:monospace;font-size:11px;padding:2px 7px;border-radius:99px;background:#102536;color:var(--accent);border:1px solid #1e4260;}
.leds{display:flex;flex-wrap:wrap;gap:10px;align-items:center;font-family:monospace;font-size:11px;}
.led{display:inline-flex;align-items:center;gap:4px;font-weight:700;}
.dot{width:8px;height:8px;border-radius:50%;background:#475569;display:inline-block;}
.dot.ok{background:var(--ok);box-shadow:0 0 6px var(--ok);}
.dot.warn{background:var(--warn);box-shadow:0 0 6px var(--warn);}
.dot.err{background:var(--err);box-shadow:0 0 6px var(--err);}
.hdr-links{display:flex;gap:6px;align-items:center;flex-wrap:wrap;}
.tabs{display:flex;gap:4px;padding:8px 12px 0;border-bottom:1px solid var(--border);background:var(--panel2);overflow-x:auto;}
.tab{background:transparent;color:var(--muted);border:1px solid transparent;border-bottom:none;border-radius:8px 8px 0 0;padding:8px 14px;font-size:12px;font-weight:700;cursor:pointer;white-space:nowrap;}
.tab.active{background:var(--bg);color:var(--accent);border-color:var(--border);}
main{max-width:1280px;margin:0 auto;padding:12px;}
.pane{display:none;}
.pane.active{display:block;}
.alert-bar{display:none;background:rgba(239,68,68,.92);color:#fff;padding:8px 12px;border-radius:8px;font-weight:800;margin-bottom:10px;text-align:center;}
.grid-2{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:10px;}
.kpi-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:8px;margin-bottom:10px;}
.kpi{background:var(--panel);border:1px solid var(--border);border-radius:10px;padding:8px 10px;}
.kpi .k-lbl{font-size:11px;color:var(--muted);font-weight:700;display:flex;justify-content:space-between;}
.kpi .k-val{font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:22px;font-weight:900;color:var(--text);margin:2px 0;}
.kpi .k-sub{font-family:monospace;font-size:11px;color:var(--muted);}
.card{background:var(--panel);border:1px solid var(--border);border-radius:10px;padding:12px;margin-bottom:10px;}
.card h2{font-size:13px;color:var(--accent);margin-bottom:8px;display:flex;justify-content:space-between;align-items:center;gap:8px;}
.btn,a.btn{display:inline-flex;align-items:center;justify-content:center;gap:4px;background:var(--panel2);color:var(--text);border:1px solid var(--border);border-radius:7px;padding:7px 11px;font-size:12px;font-weight:700;cursor:pointer;text-decoration:none;user-select:none;-webkit-user-select:none;touch-action:manipulation;}
.btn:active,a.btn:active{opacity:.75;}
.btn:disabled{opacity:.45;cursor:not-allowed;}
.btn.active{border-color:var(--accent);color:var(--accent);background:#102536;}
.btn.warn{border-color:var(--warn);color:var(--warn);}
.btn.err{border-color:var(--err);color:#fca5a5;}
.btn.cut-on{background:var(--err);border-color:#ff7b7b;color:#fff;}
.btn.test-on{background:var(--warn);border-color:#fde047;color:#0b0f14;}
.ctrl-row{display:flex;flex-wrap:wrap;gap:6px;align-items:center;}
.soft-thr{flex:1;min-width:240px;background:var(--panel2);border:1px solid var(--border);border-radius:8px;padding:6px 10px;display:flex;align-items:center;gap:8px;touch-action:none;}
.soft-thr.on{border-color:var(--warn);background:#1f190c;}
.soft-thr.rev{border-color:var(--purple);background:#1a1328;}
.soft-thr-lbl{font-size:11px;font-weight:800;font-family:monospace;color:var(--accent);min-width:128px;}
.soft-thr-track{position:relative;flex:1;height:24px;background:#0b0f14;border:1px solid var(--border);border-radius:12px;overflow:hidden;cursor:pointer;touch-action:none;}
.soft-thr-mid{position:absolute;left:50%;top:0;bottom:0;width:2px;margin-left:-1px;background:#475569;pointer-events:none;z-index:2;}
.soft-thr-tag{position:absolute;top:50%;transform:translateY(-50%);font-size:9px;font-family:monospace;font-weight:800;color:#64748b;pointer-events:none;z-index:2;}
.soft-thr-tag.l{left:6px;}
.soft-thr-tag.r{right:6px;}
.soft-thr-fill{position:absolute;left:50%;top:0;bottom:0;width:0%;background:linear-gradient(90deg,#22c55e,#f59e0b);}
.soft-thr-fill.rev{background:linear-gradient(270deg,#a78bfa,#38bdf8);}
.soft-thr-thumb{position:absolute;top:2px;bottom:2px;width:18px;margin-left:-9px;left:50%;background:#e6edf5;border:2px solid var(--warn);border-radius:9px;pointer-events:none;z-index:3;}
.chart-wrap{position:relative;width:100%;height:130px;background:#0b0f14;border:1px solid var(--border);border-radius:8px;overflow:hidden;}
.chart-wrap canvas{width:100%;height:100%;display:block;}
.form-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(190px,1fr));gap:8px;}
.form-full{grid-column:1 / -1;}
label.fld{display:flex;flex-direction:column;gap:3px;font-size:11px;color:var(--muted);}
label.fld input,label.fld select{background:#0b0f14;border:1px solid var(--border);color:var(--text);padding:6px 8px;border-radius:6px;font-size:12px;}
.kv-table{width:100%;border-collapse:collapse;font-family:monospace;font-size:12px;}
.kv-table td{padding:4px 6px;border-bottom:1px solid #1b2533;}
.kv-table td:first-child{color:var(--muted);width:42%;}
.wifi-list{display:flex;flex-wrap:wrap;gap:5px;margin-top:6px;max-height:110px;overflow-y:auto;}
.wifi-chip{background:#102536;color:var(--text);border:1px solid var(--border);border-radius:6px;padding:4px 8px;font-size:11px;font-family:monospace;cursor:pointer;}
pre.logbox{background:#080b10;border:1px solid var(--border);border-radius:8px;padding:10px;font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:11px;color:#cbd5e1;max-height:360px;overflow:auto;white-space:pre-wrap;word-break:break-all;}
.ev-list{background:#080b10;border:1px solid var(--border);border-radius:8px;padding:8px;max-height:260px;overflow:auto;display:flex;flex-direction:column;gap:5px;font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:11px;}
.ev-row{display:flex;gap:6px;align-items:flex-start;padding:4px 6px;border-radius:5px;background:#101722;border-left:3px solid var(--accent);}
.ev-row.warn{border-left-color:var(--warn);background:#1b160c;}
.ev-row.err{border-left-color:var(--err);background:#231115;}
.ev-tag{font-weight:800;white-space:nowrap;}
.ev-time{color:var(--muted);white-space:nowrap;}
.bar{height:12px;background:#0b0f14;border:1px solid var(--border);border-radius:6px;overflow:hidden;margin:8px 0;}
.bar-fill{height:100%;width:0%;background:var(--ok);transition:width .1s;}
.mono{font-family:ui-monospace,SFMono-Regular,Menlo,monospace;}
</style>
</head>
<body>
<header>
  <div class="brand">
    <h1 id="devTitle">KV-40 開発者モード</h1>
    <span class="badge" id="hdrHost">LAN / DEV</span>
  </div>
  <div class="leds">
    <span class="led"><i id="dWs" class="dot"></i>WS</span>
    <span class="led"><i id="dNet" class="dot"></i>NET:<b id="vNet">--</b></span>
    <span class="led"><i id="dVesc" class="dot"></i>VESC</span>
    <span class="led"><i id="dGps" class="dot"></i>GPS:<b id="vSat">0</b></span>
    <span class="led"><i id="dPit" class="dot"></i>PIT:<b id="vPit">IDLE</b></span>
    <span class="led" style="color:var(--muted)">HEAP:<b id="vHeap">--</b>KB</span>
  </div>
  <div class="hdr-links">
    <a class="btn" href="/rider">ライダーUI確認</a>
    <button class="btn err" onclick="rebootMcu()">再起動</button>
  </div>
</header>

<div class="tabs">
  <button class="tab active" data-tab="mon" onclick="switchTab('mon')">ライブ監視・R_pack</button>
  <button class="tab" data-tab="vesc" onclick="switchTab('vesc')">プリセット・G8・ブレーカ</button>
  <button class="tab" data-tab="sys" onclick="switchTab('sys')">Wi-Fi・システム設定</button>
  <button class="tab" data-tab="tools" onclick="switchTab('tools')">診断ログ・生JSON・OTA</button>
</div>

<main>
  <div id="alertBar" class="alert-bar"></div>

  <!-- TAB 1: ライブ監視 & R_pack -->
  <section id="pane-mon" class="pane active">
    <div class="card">
      <h2>
        <span>ライブ操作 &amp; テスト駆動</span>
        <span class="mono" style="font-size:11px;color:var(--muted)" id="vNetSummary">--</span>
      </h2>
      <div class="ctrl-row" style="margin-bottom:8px;">
        <button class="btn active" id="btnMode" onclick="cycleMode()">MODE: ECO</button>
        <button class="btn" id="btnBrk" onclick="toggleBrkMode()">BRK: OFF</button>
        <button class="btn" id="btnCut" onclick="toggleCut()">CUT: OFF</button>
        <button class="btn warn" id="btnTest" oncontextmenu="return false">TEST 3.0A</button>
        <button class="btn" onclick="resetTrip()">TRIP RST</button>
        <button class="btn" id="btnCloud" onclick="cycleCloud()">UP: AUTO</button>
      </div>
      <div class="ctrl-row">
        <div id="softThrBox" class="soft-thr">
          <span id="softThrLbl" class="soft-thr-lbl">SOFT 0% (0.0A)</span>
          <div id="softThrTrack" class="soft-thr-track">
            <span class="soft-thr-tag l">REV</span>
            <span class="soft-thr-tag r">FWD</span>
            <div class="soft-thr-mid"></div>
            <div id="softThrFill" class="soft-thr-fill"></div>
            <div id="softThrThumb" class="soft-thr-thumb"></div>
          </div>
        </div>
      </div>
    </div>

    <div class="kpi-grid">
      <div class="kpi"><div class="k-lbl"><span>SPEED</span><span id="vGpsSpd">GPS 0.0</span></div><div class="k-val" id="vSpd" style="color:var(--accent)">0.0</div><div class="k-sub">km/h | DIST <b id="vDist">0.00</b> km</div></div>
      <div class="kpi"><div class="k-lbl"><span>POWER</span><span id="vDPwr">Δ0W/s</span></div><div class="k-val" id="vPwr" style="color:var(--ok)">0</div><div class="k-sub">W | EFF <b id="vEff">--</b></div></div>
      <div class="kpi"><div class="k-lbl"><span>SYS EFF</span><span id="vRpack">R 1.30Ω</span></div><div class="k-val" id="vSysEff" style="color:var(--muted)">--%</div><div class="k-sub">ESC+M <b id="vEmEff">--%</b> | Pmech <b id="vPmech">0</b>W</div></div>
      <div class="kpi"><div class="k-lbl"><span>BATT V</span><span id="vSoc">100%</span></div><div class="k-val" id="vVbat">0.0</div><div class="k-sub">V | Wh <b id="vWh">0.00</b> / Ah <b id="vAh">0.000</b></div></div>
      <div class="kpi"><div class="k-lbl"><span>BATT A</span><span id="vDIbat">Δ0.0A/s</span></div><div class="k-val" id="vIbat">0.0</div><div class="k-sub">A (CP30-BA 5.0A基準)</div></div>
      <div class="kpi"><div class="k-lbl"><span>MOTOR A</span><span id="vDuty">DUTY 0%</span></div><div class="k-val" id="vImot" style="color:var(--eva)">0.0</div><div class="k-sub">A | MOTOR V <b id="vVmot">0.0</b> V</div></div>
      <div class="kpi"><div class="k-lbl"><span>ESC TEMP</span><span id="vFault">FLT 0</span></div><div class="k-val" id="vTemp">0.0</div><div class="k-sub">℃ | DIR <b id="vDir">--</b></div></div>
      <div class="kpi"><div class="k-lbl"><span>BREAKER</span><span id="vBrkMode">OFF</span></div><div class="k-val" id="vBrk" style="color:var(--ok)">0%</div><div class="k-sub">発動 <button type="button" class="btn" style="padding:0 5px;font-size:10px;" onclick="stepDevBrkSafe(-5)">-</button><b id="vBrkS">95</b>%<button type="button" class="btn" style="padding:0 5px;font-size:10px;" onclick="stepDevBrkSafe(5)">+</button> | θ <b id="vBrkT">0</b></div></div>
      <div class="kpi"><div class="k-lbl"><span>THROTTLE</span><span id="vCmdA">CMD 0.0A</span></div><div class="k-val" id="vThr">0%</div><div class="k-sub">G8 <b id="vG8">0</b> (<b id="vG8v">0.00V</b>)</div></div>
    </div>

    <div class="grid-2">
      <div class="card">
        <h2><span>センサー・通信詳細</span></h2>
        <table class="kv-table">
          <tr><td>AtomS3R G8 ADC</td><td id="tG8">0 (0.00V)</td></tr>
          <tr><td>IMU 加速度 (X/Y/Z)</td><td id="tImu">0.00 / 0.00 / 0.00 G</td></tr>
          <tr><td>GPS 座標 / Fix</td><td id="tGps">NO FIX (sat=0)</td></tr>
          <tr><td>STA / SoftAP</td><td id="tNet">--</td></tr>
          <tr><td>Cloudflare / PSRAM Q</td><td id="tCloud">--</td></tr>
          <tr><td>Camera / Free Heap</td><td id="tSys">--</td></tr>
        </table>
      </div>
      <div class="card">
        <h2>
          <span>電池パック内部抵抗 (R_pack) 実測</span>
          <span class="ctrl-row">
            <button type="button" class="btn active" id="btnRpackMeas" onclick="toggleRpackMeas()">計測開始</button>
            <button type="button" class="btn" onclick="clearRpackMeas()">クリア</button>
            <button type="button" class="btn warn" id="btnRpackApply" onclick="applyMeasuredRpack()" disabled>即時保存</button>
          </span>
        </h2>
        <div class="mono" style="display:flex;flex-wrap:wrap;gap:10px;align-items:center;font-size:12px;margin-bottom:6px;">
          <span>R_pack: <b id="rpEst" style="color:var(--accent);font-size:15px;">--</b> Ω</span>
          <span>1セル: <b id="rpCell">--</b> mΩ</span>
          <span>V_ocv: <b id="rpVocv">--</b> V</span>
          <span>R²: <b id="rpR2">--</b></span>
          <span>N=<b id="rpN">0</b> / ΔI=<b id="rpDi">0.0</b>A</span>
          <span id="rpSt" style="color:var(--muted)">待機中</span>
        </div>
        <div class="chart-wrap"><canvas id="chRpack"></canvas></div>
        <div style="font-size:11px;color:var(--muted);margin-top:6px;">※計測開始後、無負荷(0A)↔負荷(ΔI≧2A)を2〜3回切り替えます。時系列グラフは Pit Monitor PWA で確認してください。</div>
      </div>
    </div>
  </section>

  <!-- TAB 2: プリセット・G8校正・ブレーカ -->
  <section id="pane-vesc" class="pane">
    <div class="grid-2">
      <div class="card">
        <h2><span>40S1P 電源・出力プリセット (VESC+MCU即時切替)</span><span id="cPreSt" class="mono" style="font-size:11px;color:var(--ok)">待機中</span></h2>
        <div style="display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-bottom:10px;">
          <button type="button" class="btn active" id="preBtn0" onclick="selectPreset(0)">P1</button>
          <button type="button" class="btn" id="preBtn1" onclick="selectPreset(1)">P2</button>
          <button type="button" class="btn" id="preBtn2" onclick="selectPreset(2)">P3</button>
        </div>
        <div class="form-grid" style="margin-bottom:10px;">
          <label class="fld form-full">スロット名<input id="cPreName" maxlength="20"></label>
          <label class="fld">VESCモーター最大 [A]<input id="cVescMotA" type="number" min="5" max="55" step="1"></label>
          <label class="fld">VESC電池最大 [A]<input id="cVescBatA" type="number" min="2" max="45" step="1"></label>
          <label class="fld">VESCカット開始 [V]<input id="cCutStart" type="number" min="25" max="56" step="0.5"></label>
          <label class="fld">VESCカット終了 [V]<input id="cCutEnd" type="number" min="24" max="54" step="0.5"></label>
          <label class="fld">MCU低電圧制限 [V]<input id="cLowV" type="number" min="24" max="60" step="0.5"></label>
          <label class="fld">ECO上限 [A]<input id="cEcoA" type="number" min="1" max="60" step="0.5"></label>
          <label class="fld">NORM上限 [A]<input id="cNormA" type="number" min="1" max="60" step="0.5"></label>
          <label class="fld">FULL上限 [A]<input id="cFullA" type="number" min="1" max="60" step="0.5"></label>
        </div>
        <div class="ctrl-row">
          <button type="button" class="btn active" style="flex:1;" onclick="applyPreset(false)">即時適用</button>
          <button type="button" class="btn warn" style="flex:1;" onclick="applyPreset(true)">スロット上書き保存＆適用</button>
        </div>
      </div>

      <div class="card">
        <h2><span>VESCブリッジ &amp; G8スロットル校正</span></h2>
        <div style="background:#0b0f14;border:1px solid var(--border);border-radius:8px;padding:8px 10px;margin-bottom:10px;font-size:12px;">
          <div style="color:var(--muted);margin-bottom:4px;">VESC Tool 透過 TCP-UART ブリッジ</div>
          <div class="ctrl-row" style="justify-content:space-between;">
            <b class="mono" id="vBridgeAddr">--:65102</b>
            <button type="button" class="btn" onclick="copyBridge()">コピー</button>
          </div>
        </div>
        <div style="background:#0b0f14;border:1px solid var(--border);border-radius:8px;padding:8px 10px;margin-bottom:10px;">
          <div class="ctrl-row" style="justify-content:space-between;margin-bottom:4px;">
            <b style="font-size:12px;color:var(--accent);">FOC ホールセンサー同定 (5.5A / 約10秒)</b>
            <label style="display:inline-flex;align-items:center;gap:5px;font-size:11px;color:var(--text);cursor:pointer;">
              <input id="cAutoHall" type="checkbox" checked onchange="toggleAutoHall(this.checked)" style="width:auto;">始動時に自動実行
            </label>
          </div>
          <div class="ctrl-row" style="justify-content:space-between;">
            <span id="cHallSt" class="mono" style="font-size:11px;color:var(--muted);">主電源(24V以上)待機中 / 手動実行も可</span>
            <button id="btnHallDet" type="button" class="btn active" onclick="runHallDetect()">HALL再同定</button>
          </div>
        </div>
        <div style="background:#0b0f14;border:1px solid var(--border);border-radius:8px;padding:8px 10px;margin-bottom:10px;font-family:monospace;font-size:11px;">
          <div class="ctrl-row" style="justify-content:space-between;">
            <span>G8 ADC: <b id="cRawAdc" style="color:var(--accent)">0 (0.00V)</b></span>
            <span class="ctrl-row">
              <button type="button" class="btn" style="padding:4px 8px;" onclick="setAdcMin()">最小セット</button>
              <button type="button" class="btn" style="padding:4px 8px;" onclick="setAdcMax()">最大セット</button>
            </span>
          </div>
        </div>
        <div class="form-grid">
          <label class="fld">G8 ADC最小 (0%)<input id="cThrMin" type="number" min="0" max="4095" step="1"></label>
          <label class="fld">G8 ADC最大 (100%)<input id="cThrMax" type="number" min="0" max="4095" step="1"></label>
          <label class="fld">スロットル不感帯 [%]<input id="cThrDb" type="number" min="0" max="30" step="1"></label>
          <label class="fld">スロットル上限カット [V]<input id="cThrCutV" type="number" min="1.5" max="3.5" step="0.05"></label>
          <label class="fld">テスト駆動 [A] (最大8A)<input id="cTestA" type="number" min="0.5" max="8" step="0.5"></label>
          <label class="fld">モーター回転方向 (VESC)<select id="cMotInv"><option value="1">反転 ON (現在の正方向)</option><option value="0">標準 OFF (逆回転)</option></select></label>
        </div>
        <div style="margin-top:10px;display:flex;justify-content:flex-end;">
          <button type="button" class="btn active" onclick="saveCfg()">全設定をNVS保存して再起動</button>
        </div>
      </div>
    </div>

    <div class="card">
      <h2>
        <span>ブレーカ保護アシスト (CP30-BA 5A 流体電磁式)</span>
        <span id="cBrkSt" class="mono" style="font-size:11px;color:var(--ok)">待機中</span>
      </h2>
      <div class="form-grid" style="margin-bottom:8px;">
        <label class="fld">自動制限アシスト<select id="cBrkMode"><option value="0">OFF (表示のみ)</option><option value="1">ON (設定位置で自動制限)</option></select></label>
        <label class="fld">発動位置 / 安全率 [<b id="cBrkSafeLbl">95</b>%] (50〜125%)<input id="cBrkSafe" type="range" min="50" max="125" step="1" value="95" oninput="updateBrkPreview()"></label>
        <label class="fld">不動作アンカー I_hold [A]<input id="cBrkHold" type="number" min="2" max="15" step="0.1" value="5.0" oninput="updateBrkPreview()"></label>
        <label class="fld">戻り時定数 τ_cool [s]<input id="cBrkTau" type="number" min="3" max="180" step="1" value="20" oninput="updateBrkPreview()"></label>
        <label class="fld">遮断しきい値 θ_trip [A²s]<input id="cBrkTrip" type="number" min="50" max="5000" step="10" value="760" oninput="updateBrkPreview()"></label>
      </div>
      <div id="cBrkPreview" class="mono" style="background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:6px 8px;margin-bottom:8px;font-size:11px;color:var(--accent);">--</div>
      <div class="ctrl-row">
        <button type="button" class="btn active" onclick="applyBreakerLive(false)">再起動なしで即時適用＆NVS保存</button>
        <button type="button" class="btn" onclick="applyBreakerLive(true)">積算θを0リセット</button>
        <span style="font-size:11px;color:var(--muted);">※試走ログからの τ / θ_trip / R_pack 自動学習は Pit Monitor PWA 側で行い、算出値をここへ反映してください。</span>
      </div>
    </div>
  </section>

  <!-- TAB 3: Wi-Fi・システム設定 -->
  <section id="pane-sys" class="pane">
    <div class="grid-2">
      <div class="card">
        <h2><span>Wi-Fi (STA) 設定</span><span class="mono" style="font-size:11px;color:var(--muted)">SoftAPは常時維持</span></h2>
        <div id="cNetInfo" class="mono" style="background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:6px 8px;margin-bottom:8px;font-size:11px;color:var(--muted);">接続情報取得中...</div>
        <div class="form-grid" style="margin-bottom:8px;">
          <label class="fld form-full">Wi-Fi SSID (2.4GHz)<input id="cSsid" type="text" autocomplete="off" autocorrect="off" autocapitalize="off" spellcheck="false"></label>
          <label class="fld form-full">Wi-Fi パスワード<input id="cPass" type="text" autocomplete="off" autocorrect="off" autocapitalize="off" spellcheck="false"></label>
        </div>
        <div style="background:#0b0f14;border:1px solid var(--border);border-radius:8px;padding:8px;">
          <div class="ctrl-row">
            <button id="btnWifiScan" type="button" class="btn" style="flex:1;" onclick="scanWifi()">周囲2.4GHzスキャン</button>
            <button id="btnWifiConn" type="button" class="btn active" style="flex:1;" onclick="connectWifiNow()">Wi-Fi保存＆即時接続</button>
          </div>
          <div id="cWifiSt" class="mono" style="font-size:11px;color:var(--muted);margin-top:6px;">タップでSSID入力</div>
          <div id="cWifiList" class="wifi-list"></div>
        </div>
      </div>

      <div class="card">
        <h2><span>クラウド・車体諸元・カメラ・HUD設定</span></h2>
        <div class="form-grid">
          <label class="fld form-full">Cloudflare Ingest URL<input id="cUrl"></label>
          <label class="fld">認証キー (X-KV40-Key)<input id="cKey"></label>
          <label class="fld">車両ID<input id="cVeh"></label>
          <label class="fld">クラウド送信 (起動時)<select id="cCloudMode"><option value="0">AUTO (走行/操作時のみ)</option><option value="1">ON (常時送信)</option><option value="2">OFF (停止)</option></select></label>
          <label class="fld">タイヤ外周長 [m]<input id="cWheel" type="number" step="0.001"></label>
          <label class="fld">モーター極対数<input id="cPole" type="number" step="1"></label>
          <label class="fld">電池総容量 [Wh]<input id="cCap" type="number" step="0.5"></label>
          <label class="fld">電池内部抵抗 R_pack [Ω]<input id="cRpack" type="number" min="0.05" max="10" step="0.05"></label>
          <label class="fld">過電圧警告 [V]<input id="cHighV" type="number" min="30" max="62" step="0.5"></label>
          <label class="fld">ライダーHUD 画面回転<select id="cHudRot"><option value="0">AUTO (縦持ち時→90°横化)</option><option value="1">0°</option><option value="2">90°</option><option value="3">180°</option><option value="4">270°</option></select></label>
          <label class="fld">カメラ上下反転<select id="cVflip"><option value="1">反転 ON</option><option value="0">反転 OFF</option></select></label>
          <label class="fld">カメラ左右反転(ミラー)<select id="cHmirror"><option value="0">通常 (OFF)</option><option value="1">ミラー (ON)</option></select></label>
          <label class="fld">カメラ品質モード<select id="cCamMode"><option value="0">AUTO (動的適応)</option><option value="1">HIGH (Q65)</option><option value="2">LITE (Q28)</option></select></label>
        </div>
        <div class="ctrl-row" style="justify-content:space-between;margin-top:12px;">
          <button type="button" class="btn err" onclick="resetCfg()">NVS初期値戻し</button>
          <div class="ctrl-row">
            <button type="button" class="btn" onclick="loadConfig()">再読込</button>
            <button type="button" class="btn active" onclick="saveCfg()">保存して再起動</button>
          </div>
        </div>
      </div>
    </div>
  </section>

  <!-- TAB 4: 診断ログ・生JSON・OTA -->
  <section id="pane-tools" class="pane">
    <div class="card">
      <h2>
        <span>アプリ・エラー履歴 (/api/events)</span>
        <span class="ctrl-row">
          <button type="button" class="btn active" onclick="fetchEvents()">履歴更新</button>
          <button type="button" class="btn err" onclick="clearEvents()">履歴クリア</button>
        </span>
      </h2>
      <div id="eventList" class="ev-list"><span style="color:var(--muted)">履歴なし</span></div>
    </div>
    <div class="grid-2">
      <div class="card">
        <h2>
          <span>システム診断ログ (/logs)</span>
          <span class="ctrl-row">
            <button type="button" class="btn" id="btnAutoLog" onclick="toggleAutoLog()">自動更新: OFF</button>
            <button type="button" class="btn active" onclick="fetchLogs()">更新</button>
          </span>
        </h2>
        <pre id="logBox" class="logbox">読込待機中...</pre>
      </div>
      <div class="card">
        <h2><span>無線OTAファームウェア更新</span></h2>
        <p style="font-size:12px;color:var(--muted);margin-bottom:8px;">PlatformIOでビルドした <code>firmware.bin</code> を送信します。更新中はカメラとVESC通信を停止し、完了後に自動再起動します。</p>
        <input id="otaFile" type="file" accept=".bin,application/octet-stream" style="width:100%;margin-bottom:8px;padding:8px;background:#0b0f14;border:1px solid var(--border);border-radius:6px;color:var(--text);">
        <button id="btnOtaGo" type="button" class="btn active" onclick="uploadOta()">OTA書き込み開始</button>
        <div class="bar"><div id="otaFill" class="bar-fill"></div></div>
        <div id="otaSt" class="mono" style="font-size:12px;color:var(--muted);">待機中</div>
        <h2 style="margin-top:14px;"><span>最新テレメトリ生JSON (WS :82)</span></h2>
        <pre id="rawJsonBox" class="logbox" style="max-height:180px;">接続待ち...</pre>
      </div>
    </div>
  </section>
</main>

<script>
const MODES = ['ECO', 'NORM', 'FULL'];
const CLOUD_MODES = ['AUTO', 'ON', 'OFF'];
let ws = null, mode = 0, brkOn = false, brkSafePct = 95, cloudMode = 0, cut = false;
let lowVoltWarn = 42.0, highVoltWarn = 56.5, testAmps = 3.0, lastRawAdc = 0, testTimer = null, softThrVal = 0, softThrTimer = null;
let autoLogTimer = null;
let presetsData = [
  {name:'40S1P 鈴鹿本番', vescMotA:30, vescBatA:15, cutStartV:35, cutEndV:31, lowVoltWarn:36, ecoA:10, normA:18, fullA:28},
  {name:'40S1P 標準練習', vescMotA:30, vescBatA:15, cutStartV:40, cutEndV:36, lowVoltWarn:42, ecoA:10, normA:18, fullA:28},
  {name:'40S1P 登坂粘り', vescMotA:42, vescBatA:18, cutStartV:33, cutEndV:29, lowVoltWarn:32, ecoA:12, normA:24, fullA:40}
];
let selPreset = 0;

function switchTab(id){
  document.querySelectorAll('.tab').forEach(b => b.classList.toggle('active', b.dataset.tab === id));
  document.querySelectorAll('.pane').forEach(p => p.classList.toggle('active', p.id === 'pane-' + id));
  if(id === 'tools'){ fetchLogs(); fetchEvents(); }
}
function setDot(id, cls){ const e = document.getElementById(id); if(e) e.className = 'dot ' + cls; }
function sendCmd(obj){ if(ws && ws.readyState === 1) ws.send(JSON.stringify(obj)); }
function cycleMode(){ mode = (mode + 1) % 3; sendCmd({cmd:'mode', val:mode}); }
function toggleBrkMode(){
  brkOn = !brkOn;
  sendCmd({cmd:'brk_mode', val:brkOn ? 1 : 0});
  const bb = document.getElementById('btnBrk');
  if(bb){ bb.textContent = brkOn ? 'BRK: ON' : 'BRK: OFF'; bb.className = brkOn ? 'btn active' : 'btn'; }
  const cm = document.getElementById('cBrkMode');
  if(cm) cm.value = brkOn ? '1' : '0';
}
function stepDevBrkSafe(delta){
  brkSafePct = Math.max(50, Math.min(125, Math.round(brkSafePct + delta)));
  const el = document.getElementById('vBrkS');
  if(el) el.textContent = String(brkSafePct);
  const sl = document.getElementById('cBrkSafe');
  if(sl){ sl.value = String(brkSafePct); updateBrkPreview(); }
  sendCmd({cmd:'brk_safety', val:brkSafePct / 100.0});
}
function toggleCut(){ cut = !cut; sendCmd({cmd:'cut', val:cut ? 1 : 0}); }
function resetTrip(){ sendCmd({cmd:'reset_trip'}); }
function cycleCloud(){
  cloudMode = (cloudMode + 1) % 3;
  updateCloudBtn(cloudMode, 0);
  sendCmd({cmd:'cloud_mode', val:cloudMode});
}
function updateCloudBtn(cm, active){
  const btn = document.getElementById('btnCloud');
  if(!btn) return;
  btn.textContent = 'UP: ' + (CLOUD_MODES[cm] || 'AUTO');
  btn.className = (cm === 1 || (cm === 0 && active)) ? 'btn active' : 'btn';
}

function startTestDrive(ev){
  if(ev && ev.cancelable) ev.preventDefault();
  if(cut || testTimer) return;
  const b = document.getElementById('btnTest');
  if(b){ b.classList.add('test-on'); b.textContent = 'RUN ' + testAmps.toFixed(1) + 'A!'; }
  sendCmd({cmd:'test_drive', amps:testAmps});
  testTimer = setInterval(() => sendCmd({cmd:'test_drive', amps:testAmps}), 150);
}
function stopTestDrive(ev){
  if(ev && ev.cancelable) ev.preventDefault();
  if(testTimer){ clearInterval(testTimer); testTimer = null; }
  sendCmd({cmd:'test_stop'});
  const b = document.getElementById('btnTest');
  if(b){ b.classList.remove('test-on'); b.textContent = 'TEST ' + testAmps.toFixed(1) + 'A'; }
}
(function bindTestBtn(){
  const b = document.getElementById('btnTest');
  if(!b) return;
  b.addEventListener('pointerdown', startTestDrive);
  b.addEventListener('pointerup', stopTestDrive);
  b.addEventListener('pointerleave', stopTestDrive);
  b.addEventListener('pointercancel', stopTestDrive);
  window.addEventListener('blur', stopTestDrive);
})();

function updateSoftThr(pct, active){
  const fill = document.getElementById('softThrFill');
  const thumb = document.getElementById('softThrThumb');
  const box = document.getElementById('softThrBox');
  const lbl = document.getElementById('softThrLbl');
  let v = active ? Math.max(-100, Math.min(100, Math.round(pct))) : 0;
  if(Math.abs(v) < 4) v = 0;
  softThrVal = v;
  const half = Math.abs(softThrVal) / 2;
  if(fill){
    fill.className = softThrVal < 0 ? 'soft-thr-fill rev' : 'soft-thr-fill';
    fill.style.left = (softThrVal < 0 ? (50 - half) : 50) + '%';
    fill.style.width = half + '%';
  }
  if(thumb){
    thumb.style.left = (50 + softThrVal / 2) + '%';
    thumb.style.borderColor = softThrVal < 0 ? 'var(--purple)' : 'var(--warn)';
  }
  if(box) box.className = softThrVal > 0 ? 'soft-thr on' : (softThrVal < 0 ? 'soft-thr rev' : 'soft-thr');
  if(lbl && !active) lbl.textContent = 'SOFT 0% (0.0A)';
  if(softThrVal !== 0 && !cut){
    sendCmd({cmd:'soft_thr', val: softThrVal / 100.0});
    if(!softThrTimer){
      softThrTimer = setInterval(() => {
        if(softThrVal !== 0 && !cut) sendCmd({cmd:'soft_thr', val: softThrVal / 100.0});
      }, 150);
    }
  } else {
    if(softThrTimer){ clearInterval(softThrTimer); softThrTimer = null; }
    sendCmd({cmd:'soft_thr', val: 0});
  }
}
(function bindSoftThr(){
  const trk = document.getElementById('softThrTrack');
  if(!trk) return;
  let dragging = false;
  const calcPct = (cx) => {
    const r = trk.getBoundingClientRect();
    return Math.max(-100, Math.min(100, Math.round((((cx - r.left) / Math.max(1, r.width)) * 2.0 - 1.0) * 100)));
  };
  const onStop = (ev) => { if(ev && ev.cancelable) ev.preventDefault(); dragging = false; updateSoftThr(0, false); };
  trk.addEventListener('pointerdown', (ev) => {
    if(ev.cancelable) ev.preventDefault();
    dragging = true;
    try { trk.setPointerCapture(ev.pointerId); } catch(e){}
    updateSoftThr(calcPct(ev.clientX), true);
  });
  trk.addEventListener('pointermove', (ev) => {
    if(!dragging) return;
    if(ev.cancelable) ev.preventDefault();
    updateSoftThr(calcPct(ev.clientX), true);
  });
  trk.addEventListener('pointerup', onStop);
  trk.addEventListener('pointercancel', onStop);
  trk.addEventListener('lostpointercapture', onStop);
  window.addEventListener('blur', onStop);
})();

function renderPresetTabs(){
  for(let i = 0; i < 3; i++){
    const b = document.getElementById('preBtn' + i);
    if(!b) continue;
    const nm = (presetsData[i] && presetsData[i].name) ? presetsData[i].name : ('P' + (i + 1));
    b.textContent = (i + 1) + ':' + nm.slice(0, 8);
    b.className = (i === selPreset) ? 'btn active' : 'btn';
  }
}
function selectPreset(idx){
  selPreset = Math.max(0, Math.min(2, idx));
  renderPresetTabs();
  const p = presetsData[selPreset];
  if(!p) return;
  document.getElementById('cPreName').value  = p.name || '';
  document.getElementById('cVescMotA').value = p.vescMotA;
  document.getElementById('cVescBatA').value = p.vescBatA;
  document.getElementById('cCutStart').value = p.cutStartV;
  document.getElementById('cCutEnd').value   = p.cutEndV;
  document.getElementById('cLowV').value     = p.lowVoltWarn;
  document.getElementById('cEcoA').value     = p.ecoA;
  document.getElementById('cNormA').value    = p.normA;
  document.getElementById('cFullA').value    = p.fullA;
  const st = document.getElementById('cPreSt');
  if(st){ st.style.color = 'var(--muted)'; st.textContent = 'P' + (selPreset + 1) + ' 読込済 (未適用)'; }
}
async function applyPreset(saveSlot){
  const st = document.getElementById('cPreSt');
  const body = {
    slot: selPreset, saveSlot: !!saveSlot,
    name: document.getElementById('cPreName').value || ('P' + (selPreset + 1)),
    vescMotA: parseFloat(document.getElementById('cVescMotA').value) || 30,
    vescBatA: parseFloat(document.getElementById('cVescBatA').value) || 15,
    cutStartV: parseFloat(document.getElementById('cCutStart').value) || 35,
    cutEndV: parseFloat(document.getElementById('cCutEnd').value) || 31,
    lowVoltWarn: parseFloat(document.getElementById('cLowV').value) || 36,
    ecoA: parseFloat(document.getElementById('cEcoA').value) || 10,
    normA: parseFloat(document.getElementById('cNormA').value) || 18,
    fullA: parseFloat(document.getElementById('cFullA').value) || 28
  };
  if(st){ st.style.color = 'var(--warn)'; st.textContent = 'VESCへ書込中...'; }
  try{
    const r = await fetch('/api/preset/apply', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
    const j = await r.json();
    if(j.ok){
      if(saveSlot) presetsData[selPreset] = Object.assign({}, body);
      renderPresetTabs();
      lowVoltWarn = body.lowVoltWarn;
      if(st){
        st.style.color = j.vescSynced ? 'var(--ok)' : 'var(--warn)';
        st.textContent = j.vescSynced ? ((saveSlot ? '登録＋' : '') + 'VESC反映完了!') : 'MCU反映済(VESC未接続)';
      }
    } else {
      if(st){ st.style.color = 'var(--err)'; st.textContent = '失敗: ' + (j.msg || 'ERR'); }
    }
  }catch(e){
    if(st){ st.style.color = 'var(--err)'; st.textContent = '通信エラー'; }
  }
}

function setAdcMin(){ document.getElementById('cThrMin').value = lastRawAdc; }
function setAdcMax(){ document.getElementById('cThrMax').value = lastRawAdc; }
function copyBridge(){
  const txt = document.getElementById('vBridgeAddr').textContent || '';
  if(navigator.clipboard) navigator.clipboard.writeText(txt).catch(()=>{});
}
let hallManualBusy = false, lastHallTblStr = '', prevHallWsState = -1;
function renderHallStatus(state, err, tbl){
  if(hallManualBusy) return;
  if(Array.isArray(tbl) && tbl[0] === 255) lastHallTblStr = ' [' + tbl.join(',') + ']';
  const st = document.getElementById('cHallSt');
  const btn = document.getElementById('btnHallDet');
  if(!st) return;
  if(state === 1){
    st.style.color = 'var(--warn)';
    st.textContent = '同定計測中(約10秒・車輪回転中)...';
    if(btn) btn.disabled = true;
  } else {
    if(btn) btn.disabled = false;
    if(state === 2){
      st.style.color = 'var(--ok)';
      st.textContent = '同定・保存完了' + lastHallTblStr;
    } else if(state === 3){
      st.style.color = 'var(--err)';
      st.textContent = '前回同定エラー (err=' + (err ?? 255) + ' / 既存値を維持)';
    } else if(state === 4){
      st.style.color = 'var(--muted)';
      st.textContent = '自動同定スキップ (手動実行可)';
    } else {
      st.style.color = 'var(--muted)';
      st.textContent = '主電源(24V以上)・停車で自動実行待機中';
    }
  }
}
async function toggleAutoHall(en){
  try{
    await fetch('/api/vesc/auto_hall', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({autoHall: !!en})});
  }catch(e){}
}
async function runHallDetect(){
  if(!confirm('後輪が浮いて安全であることを確認し、ホールセンサー再同定(約10秒)を実行しますか？')) return;
  const btn = document.getElementById('btnHallDet');
  const st  = document.getElementById('cHallSt');
  hallManualBusy = true;
  if(btn) btn.disabled = true;
  if(st){ st.style.color = 'var(--warn)'; st.textContent = '手動計測中(約10秒)...'; }
  try{
    const r = await fetch('/api/vesc/detect_hall', {method:'POST'});
    const j = await r.json();
    if(j.ok){
      lastHallTblStr = Array.isArray(j.hall) ? (' [' + j.hall.join(',') + ']') : '';
      if(st){ st.style.color = 'var(--ok)'; st.textContent = '同定・保存完了' + lastHallTblStr; }
    } else {
      if(st){ st.style.color = 'var(--err)'; st.textContent = '失敗: ' + (j.msg || ('err=' + j.err)); }
    }
  }catch(e){
    if(st){ st.style.color = 'var(--err)'; st.textContent = '通信エラー'; }
  }
  hallManualBusy = false;
  if(btn) btn.disabled = false;
}

async function loadConfig(){
  try{
    const r = await fetch('/api/config');
    const c = await r.json();
    document.getElementById('cSsid').value = c.ssid || '';
    document.getElementById('cPass').value = c.pass || '';
    document.getElementById('cUrl').value  = c.url || '';
    document.getElementById('cKey').value  = c.key || '';
    document.getElementById('cVeh').value  = c.veh || '';
    document.getElementById('cWheel').value = c.wheel || 1.115;
    document.getElementById('cPole').value  = c.pole || 23;
    document.getElementById('cMotInv').value = (c.motorInvert === false) ? '0' : '1';
    const ahEl = document.getElementById('cAutoHall');
    if(ahEl) ahEl.checked = (c.autoHall !== false);
    if(c.hallState !== undefined) renderHallStatus(c.hallState, c.hallErr, c.hallTable);
    document.getElementById('cHudRot').value = String(c.hudRot ?? 0);
    document.getElementById('cCap').value   = c.cap || 96;
    document.getElementById('cRpack').value = c.rpack ?? 1.30;
    document.getElementById('cBrkMode').value = (c.brkMode ? '1' : '0');
    document.getElementById('cBrkHold').value = (c.brkHoldA ?? 5.0).toFixed(1);
    document.getElementById('cBrkTau').value  = Math.round(c.brkTauS ?? 20);
    document.getElementById('cBrkTrip').value = Math.round(c.brkTrip ?? 760);
    brkSafePct = Math.round((c.brkSafety ?? 0.95) * 100);
    document.getElementById('cBrkSafe').value = brkSafePct;
    updateBrkPreview();
    document.getElementById('cLowV').value     = c.lowVoltWarn ?? 42.0;
    document.getElementById('cHighV').value    = c.highVoltWarn ?? 56.5;
    document.getElementById('cEcoA').value     = c.ecoA ?? 10.0;
    document.getElementById('cNormA').value    = c.normA ?? 18.0;
    document.getElementById('cFullA').value    = c.fullA ?? 28.0;
    document.getElementById('cTestA').value    = c.testAmps ?? 3.0;
    document.getElementById('cThrDb').value    = Math.round((c.thrDeadband ?? 0.05) * 100);
    document.getElementById('cCloudMode').value = String(c.cloudMode ?? 0);
    document.getElementById('cVflip').value    = (c.camVflip === false) ? '0' : '1';
    document.getElementById('cHmirror').value  = c.camHmirror ? '1' : '0';
    document.getElementById('cCamMode').value  = String(c.camMode ?? 0);
    document.getElementById('cThrCutV').value  = (c.thrCutV ?? 2.80).toFixed(2);
    document.getElementById('cThrMin').value   = c.thrMin ?? 1300;
    document.getElementById('cThrMax').value   = c.thrMax ?? 2786;
    if(Array.isArray(c.presets) && c.presets.length === 3) presetsData = c.presets;
    selPreset = Math.max(0, Math.min(2, c.activePreset ?? 0));
    renderPresetTabs();
    const ap = presetsData[selPreset] || presetsData[0];
    document.getElementById('cPreName').value  = ap.name || '';
    document.getElementById('cVescMotA').value = c.vescMotA ?? ap.vescMotA;
    document.getElementById('cVescBatA').value = c.vescBatA ?? ap.vescBatA;
    document.getElementById('cCutStart').value = c.vescCutStart ?? ap.cutStartV;
    document.getElementById('cCutEnd').value   = c.vescCutEnd ?? ap.cutEndV;
    document.getElementById('vBridgeAddr').textContent = (c.staIp || location.hostname) + ':' + (c.vescPort || 65102);
    const staLine = c.staConnected
      ? ('STA: ' + (c.staSsid || '--') + ' (' + (c.staIp || '--') + ' ' + (c.staRssi ?? 0) + 'dBm)')
      : 'STA: 未接続';
    const apLine = 'AP: ' + (c.apSsid || 'KV40-HUD') + ' (' + (c.apIp || '192.168.4.1') + ' / ' + (c.apClients ?? 0) + '台)';
    document.getElementById('cNetInfo').textContent = staLine + ' | ' + apLine;
    const vehName = c.veh || 'KV-40';
    const macTail = (c.mac || '').replace(/:/g, '').slice(-4);
    document.getElementById('devTitle').textContent = vehName + ' 開発者モード';
    document.title = vehName + ' 開発者モード';
    document.getElementById('hdrHost').textContent = location.hostname + (macTail ? (' [' + macTail + ']') : '');
    loadCachedWifi();
  }catch(e){}
}

function renderWifiList(nets){
  const lst = document.getElementById('cWifiList');
  const st  = document.getElementById('cWifiSt');
  if(!lst) return;
  lst.innerHTML = '';
  if(!Array.isArray(nets) || !nets.length) return;
  nets.forEach(n => {
    const b = document.createElement('button');
    b.type = 'button'; b.className = 'wifi-chip';
    b.textContent = n.ssid + ' (' + n.rssi + 'dBm ch' + n.ch + ')';
    b.onclick = () => {
      document.getElementById('cSsid').value = n.ssid;
      if(st){ st.style.color = 'var(--accent)'; st.textContent = '選択: ' + n.ssid; }
    };
    lst.appendChild(b);
  });
}
async function loadCachedWifi(){
  try{
    const r = await fetch('/api/wifi/scan?cached=1');
    const j = await r.json();
    if(j.ok && Array.isArray(j.nets) && j.nets.length){
      renderWifiList(j.nets);
      document.getElementById('cWifiSt').textContent = '検出済 ' + j.nets.length + '件';
    }
  }catch(e){}
}
async function scanWifi(){
  const btn = document.getElementById('btnWifiScan');
  const st  = document.getElementById('cWifiSt');
  if(btn) btn.disabled = true;
  if(st){ st.style.color = 'var(--warn)'; st.textContent = '2.4GHz非同期スキャン中...'; }
  try{
    for(let tries = 0; tries < 10; tries++){
      const r = await fetch('/api/wifi/scan');
      const j = await r.json();
      if(j.ok && Array.isArray(j.nets) && j.nets.length) renderWifiList(j.nets);
      if(j.ok && !j.scanning){
        if(st){ st.style.color = 'var(--ok)'; st.textContent = (j.nets ? j.nets.length : 0) + '件検出'; }
        break;
      }
      await new Promise(res => setTimeout(res, 700));
    }
  }catch(e){
    if(st){ st.style.color = 'var(--warn)'; st.textContent = 'スキャン一時断: 再試行してください'; }
  }
  if(btn) btn.disabled = false;
}
async function connectWifiNow(){
  const ssid = (document.getElementById('cSsid').value || '').trim();
  const pass = document.getElementById('cPass').value || '';
  const btn  = document.getElementById('btnWifiConn');
  const st   = document.getElementById('cWifiSt');
  if(!ssid){ if(st){ st.style.color = 'var(--err)'; st.textContent = 'SSIDが空です'; } return; }
  if(btn) btn.disabled = true;
  if(st){ st.style.color = 'var(--warn)'; st.textContent = ssid + ' へ切替中...'; }
  try{
    const r = await fetch('/api/wifi/connect', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({ssid, pass})});
    const j = await r.json();
    if(!j.ok){
      if(st){ st.style.color = 'var(--err)'; st.textContent = '失敗: ' + (j.msg || 'ERR'); }
    } else {
      if(st){ st.style.color = 'var(--ok)'; st.textContent = '切替要求送信済: ' + ssid; }
      setTimeout(loadConfig, 4000);
    }
  }catch(e){
    if(st){ st.style.color = 'var(--err)'; st.textContent = '通信エラー'; }
  }
  if(btn) btn.disabled = false;
}

async function saveCfg(){
  const body = {
    ssid: document.getElementById('cSsid').value,
    pass: document.getElementById('cPass').value,
    url:  document.getElementById('cUrl').value,
    key:  document.getElementById('cKey').value,
    veh:  document.getElementById('cVeh').value,
    wheel: parseFloat(document.getElementById('cWheel').value) || 1.115,
    pole:  parseFloat(document.getElementById('cPole').value) || 23,
    motorInvert: document.getElementById('cMotInv').value === '1',
    autoHall: document.getElementById('cAutoHall') ? document.getElementById('cAutoHall').checked : true,
    hudRot: parseInt(document.getElementById('cHudRot').value, 10) || 0,
    cap:   parseFloat(document.getElementById('cCap').value) || 96,
    rpack: parseFloat(document.getElementById('cRpack').value) || 1.30,
    brkMode:   parseInt(document.getElementById('cBrkMode').value, 10) ? 1 : 0,
    brkHoldA:  parseFloat(document.getElementById('cBrkHold').value) || 5.0,
    brkTauS:   parseFloat(document.getElementById('cBrkTau').value) || 20.0,
    brkTrip:   parseFloat(document.getElementById('cBrkTrip').value) || 760.0,
    brkSafety: (parseFloat(document.getElementById('cBrkSafe').value) || 95.0) / 100.0,
    lowVoltWarn:  parseFloat(document.getElementById('cLowV').value) || 42.0,
    highVoltWarn: parseFloat(document.getElementById('cHighV').value) || 56.5,
    ecoA:  parseFloat(document.getElementById('cEcoA').value) || 10.0,
    normA: parseFloat(document.getElementById('cNormA').value) || 18.0,
    fullA: parseFloat(document.getElementById('cFullA').value) || 28.0,
    testAmps: parseFloat(document.getElementById('cTestA').value) || 3.0,
    thrDeadband: (parseFloat(document.getElementById('cThrDb').value) || 0) / 100.0,
    cloudMode:  parseInt(document.getElementById('cCloudMode').value, 10) || 0,
    camVflip:   document.getElementById('cVflip').value === '1',
    camHmirror: document.getElementById('cHmirror').value === '1',
    camMode:    parseInt(document.getElementById('cCamMode').value, 10) || 0,
    thrCutV: parseFloat(document.getElementById('cThrCutV').value) || 2.80,
    thrMin:  parseInt(document.getElementById('cThrMin').value, 10) || 0,
    thrMax:  parseInt(document.getElementById('cThrMax').value, 10) || 4095
  };
  await fetch('/api/config', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
  alert('設定を保存しました。再起動します...');
}

function updateBrkPreview(){
  const safe = parseFloat(document.getElementById('cBrkSafe')?.value) || 95;
  const hold = parseFloat(document.getElementById('cBrkHold')?.value) || 5.0;
  const trip = parseFloat(document.getElementById('cBrkTrip')?.value) || 760;
  const lbl = document.getElementById('cBrkSafeLbl');
  if(lbl) lbl.textContent = String(Math.round(safe));
  const blk = trip * (safe / 100.0);
  const items = [6, 8, 12, 15, 20].map(I => {
    const den = I*I - hold*hold;
    return den > 0.1 ? (I + 'A:' + (blk / den).toFixed(1) + 's') : (I + 'A:∞');
  });
  const el = document.getElementById('cBrkPreview');
  if(el) el.textContent = '制限発動 θ=' + Math.round(blk) + ' / ' + Math.round(trip) + ' A²s → 冷間許容: ' + items.join(' | ');
}

async function applyBreakerLive(resetOnly){
  const st = document.getElementById('cBrkSt');
  if(resetOnly){
    sendCmd({cmd:'brk_reset'});
    if(st){ st.style.color='var(--ok)'; st.textContent='積算θリセット済'; }
    return;
  }
  const body = {
    brkMode: parseInt(document.getElementById('cBrkMode').value, 10) ? 1 : 0,
    brkHoldA: parseFloat(document.getElementById('cBrkHold').value) || 5.0,
    brkTauS: parseFloat(document.getElementById('cBrkTau').value) || 20.0,
    brkTrip: parseFloat(document.getElementById('cBrkTrip').value) || 760.0,
    brkSafety: (parseFloat(document.getElementById('cBrkSafe').value) || 95.0) / 100.0,
    rpack: parseFloat(document.getElementById('cRpack').value) || 1.30
  };
  if(st){ st.style.color='var(--warn)'; st.textContent='反映中...'; }
  try{
    const r = await fetch('/api/breaker', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
    const j = await r.json();
    if(j.ok){
      document.getElementById('cBrkTrip').value = Math.round(j.brkTrip);
      updateBrkPreview();
      if(st){ st.style.color='var(--ok)'; st.textContent='即時反映＆NVS保存完了'; }
    } else {
      if(st){ st.style.color='var(--err)'; st.textContent='失敗: ' + (j.msg || 'ERR'); }
    }
  }catch(e){
    if(st){ st.style.color='var(--err)'; st.textContent='通信エラー'; }
  }
}

async function resetCfg(){
  if(!confirm('NVS設定を初期値へ戻して再起動しますか？')) return;
  await fetch('/api/config/reset', {method:'POST'});
  alert('初期化しました。再起動します...');
}
async function rebootMcu(){
  if(!confirm('AtomS3Rを再起動しますか？')) return;
  await fetch('/api/reboot', {method:'POST'});
}
async function fetchLogs(){
  try{
    const r = await fetch('/logs');
    const txt = await r.text();
    const box = document.getElementById('logBox');
    box.textContent = txt || '(empty)';
    box.scrollTop = box.scrollHeight;
  }catch(e){}
}
async function fetchEvents(){
  try{
    const r = await fetch('/api/events');
    const j = await r.json();
    const box = document.getElementById('eventList');
    if(!box) return;
    const evs = Array.isArray(j.events) ? j.events : [];
    if(!evs.length){
      box.innerHTML = '<span style="color:var(--muted)">履歴なし</span>';
      return;
    }
    const fmtUp = (ms) => {
      const s = Math.floor((ms || 0) / 1000);
      return String(Math.floor(s / 60)).padStart(2,'0') + ':' + String(s % 60).padStart(2,'0');
    };
    box.innerHTML = evs.slice().reverse().map(e => {
      const cls = e.lv >= 2 ? 'err' : (e.lv === 1 ? 'warn' : '');
      const col = e.lv >= 2 ? 'var(--err)' : (e.lv === 1 ? 'var(--warn)' : 'var(--accent)');
      const msg = String(e.msg || '').replace(/[<>&]/g, c => ({'<':'&lt;','>':'&gt;','&':'&amp;'}[c]));
      return '<div class="ev-row ' + cls + '"><span class="ev-time">+' + fmtUp(e.ts) + '</span><span class="ev-tag" style="color:' + col + '">[' + (e.cd || 'EV') + ']</span><span>' + msg + '</span></div>';
    }).join('');
  }catch(e){}
}
async function clearEvents(){
  if(!confirm('アプリ・エラー履歴をクリアしますか？')) return;
  try{ await fetch('/api/events/clear', {method:'POST'}); fetchEvents(); }catch(e){}
}
function toggleAutoLog(){
  const b = document.getElementById('btnAutoLog');
  if(autoLogTimer){
    clearInterval(autoLogTimer); autoLogTimer = null;
    b.textContent = '自動更新: OFF'; b.className = 'btn';
  } else {
    fetchLogs(); fetchEvents();
    autoLogTimer = setInterval(() => { fetchLogs(); fetchEvents(); }, 2000);
    b.textContent = '自動更新: ON'; b.className = 'btn active';
  }
}
function uploadOta(){
  const inp = document.getElementById('otaFile');
  if(!inp.files || !inp.files.length){ alert('firmware.bin を選択してください'); return; }
  const btn = document.getElementById('btnOtaGo');
  const st = document.getElementById('otaSt');
  const fill = document.getElementById('otaFill');
  btn.disabled = true;
  st.textContent = 'アップロード開始...';
  const fd = new FormData();
  fd.append('firmware', inp.files[0]);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/update', true);
  xhr.upload.onprogress = (e) => {
    if(e.lengthComputable){
      const pct = Math.round(e.loaded * 100 / e.total);
      fill.style.width = pct + '%';
      st.textContent = '書込中: ' + pct + '% (' + Math.round(e.loaded/1024) + '/' + Math.round(e.total/1024) + ' KB)';
    }
  };
  xhr.onload = () => {
    if(xhr.status === 200){
      fill.style.width = '100%';
      st.textContent = '成功: ' + xhr.responseText + ' (再起動待機中)';
      setTimeout(() => location.reload(), 6000);
    } else {
      st.textContent = '失敗 (' + xhr.status + '): ' + xhr.responseText;
      btn.disabled = false;
    }
  };
  xhr.onerror = () => { st.textContent = '通信エラー'; btn.disabled = false; };
  xhr.send(fd);
}

function connectWs(){
  ws = new WebSocket('ws://' + location.hostname + ':82/');
  ws.onopen = () => setDot('dWs', 'ok');
  ws.onclose = () => { setDot('dWs', 'err'); setTimeout(connectWs, 1000); };
  ws.onmessage = (ev) => {
    const d = JSON.parse(ev.data);
    document.getElementById('rawJsonBox').textContent = JSON.stringify(d, null, 2);

    if(d.lvw !== undefined) lowVoltWarn = d.lvw;
    if(d.hvw !== undefined) highVoltWarn = d.hvw;
    if(d.tamp !== undefined && !testTimer){
      testAmps = d.tamp;
      const bt = document.getElementById('btnTest');
      if(bt) bt.textContent = 'TEST ' + testAmps.toFixed(1) + 'A';
    }

    document.getElementById('vSpd').textContent = d.spd.toFixed(1);
    document.getElementById('vGpsSpd').textContent = 'GPS ' + d.gspd.toFixed(1);
    document.getElementById('vDist').textContent = d.dist.toFixed(2);
    document.getElementById('vPwr').textContent = Math.round(d.pwr);
    document.getElementById('vDPwr').textContent = 'Δ' + (d.dpwr>=0?'+':'') + Math.round(d.dpwr) + 'W/s';
    document.getElementById('vEff').textContent = d.dist > 0.05 ? (d.wh / d.dist).toFixed(1) + ' Wh/km' : '--';
    const sysEl = document.getElementById('vSysEff');
    const hasEta = (typeof d.eta === 'number' && d.eta >= 0);
    if(sysEl){
      sysEl.textContent = hasEta ? (d.eta.toFixed(1) + '%') : '--%';
      sysEl.style.color = hasEta ? (d.eta >= 65 ? 'var(--ok)' : (d.eta >= 50 ? 'var(--warn)' : 'var(--err)')) : 'var(--muted)';
    }
    const emEl = document.getElementById('vEmEff');
    if(emEl) emEl.textContent = (typeof d.eeta === 'number' && d.eeta >= 0) ? (d.eeta.toFixed(1) + '%') : '--%';
    document.getElementById('vPmech').textContent = Math.round(d.pmech || 0);
    if(typeof d.rpack === 'number') document.getElementById('vRpack').textContent = 'R ' + d.rpack.toFixed(2) + 'Ω';
    document.getElementById('vVbat').textContent = d.vb.toFixed(1);
    document.getElementById('vSoc').textContent = Math.round(d.soc) + '%';
    document.getElementById('vWh').textContent = d.wh.toFixed(2);
    document.getElementById('vAh').textContent = d.ah.toFixed(3);
    document.getElementById('vIbat').textContent = d.ib.toFixed(1);
    document.getElementById('vDIbat').textContent = 'Δ' + (d.dib>=0?'+':'') + d.dib.toFixed(1) + 'A/s';
    document.getElementById('vImot').textContent = d.im.toFixed(1);
    document.getElementById('vVmot').textContent = d.vm.toFixed(1);
    document.getElementById('vDuty').textContent = 'DUTY ' + Math.round(d.duty * 100) + '%';
    document.getElementById('vTemp').textContent = d.tf.toFixed(1);
    document.getElementById('vFault').textContent = 'FLT ' + d.flt;
    document.getElementById('vDir').textContent = d.minv ? 'INV(1)' : 'STD(0)';

    const brkPct = Math.max(0, Number(d.brk) || 0);
    if(d.brks !== undefined) brkSafePct = Math.max(50, Math.min(125, Math.round(Number(d.brks) || 95)));
    const vBrkEl = document.getElementById('vBrk');
    if(vBrkEl){
      vBrkEl.textContent = Math.round(brkPct) + '%';
      vBrkEl.style.color = d.brka ? 'var(--err)' : (brkPct >= brkSafePct * 0.9 ? 'var(--warn)' : 'var(--ok)');
    }
    document.getElementById('vBrkS').textContent = String(brkSafePct);
    document.getElementById('vBrkT').textContent = Math.round(d.brkt || 0);
    if(d.brkm !== undefined){
      brkOn = (d.brkm !== 0);
      document.getElementById('vBrkMode').textContent = d.brka ? '制限中!' : (brkOn ? 'ON' : 'OFF');
      const bb = document.getElementById('btnBrk');
      bb.textContent = d.brka ? 'BRK: LIM!' : (brkOn ? 'BRK: ON' : 'BRK: OFF');
      bb.className = d.brka ? 'btn cut-on' : (brkOn ? 'btn active' : 'btn');
    }

    const thrPct = Math.round((d.thr || 0) * 100);
    document.getElementById('vThr').textContent = thrPct + '%';
    document.getElementById('vCmdA').textContent = 'CMD ' + (d.cmda || 0).toFixed(1) + 'A';
    document.getElementById('vG8').textContent = d.adc ?? 0;
    document.getElementById('vG8v').textContent = (d.madv || 0).toFixed(2) + 'V';
    const cmdA = d.cmda || 0;
    const softTag = softThrVal > 0 ? ('FWD +' + softThrVal + '%') : (softThrVal < 0 ? ('REV ' + softThrVal + '%') : 'SOFT 0%');
    document.getElementById('softThrLbl').textContent = softTag + ' (' + (cmdA > 0 ? '+' : '') + cmdA.toFixed(1) + 'A)';

    if(d.adc !== undefined){
      lastRawAdc = d.adc;
      const g8Str = d.adc + ' (' + (d.madv || 0).toFixed(2) + 'V)';
      document.getElementById('cRawAdc').textContent = g8Str;
      document.getElementById('tG8').textContent = g8Str;
    }
    document.getElementById('tImu').textContent = (d.ax||0).toFixed(2) + ' / ' + (d.ay||0).toFixed(2) + ' / ' + (d.az||0).toFixed(2) + ' G';
    document.getElementById('tGps').textContent = d.gfix ? ((d.lat||0).toFixed(6) + ', ' + (d.lon||0).toFixed(6) + ' (sat=' + d.sat + ')') : ('NO FIX (sat=' + d.sat + ')');
    document.getElementById('tNet').textContent = (d.wst===2 ? ('STA ' + d.wssid + ' ' + d.wip + ' ' + d.wrssi + 'dBm') : 'STA未接続') + ' | AP ' + (d.apn||0) + '台';
    document.getElementById('vNetSummary').textContent = (d.wst===2 ? (d.wssid + ' (' + d.wip + ')') : 'AP ONLY') + ' | AP:' + (d.apn||0) + '台';
    document.getElementById('tCloud').textContent = (CLOUD_MODES[d.upm||0]||'AUTO') + ' | sent ' + d.psent + '/' + d.ptot + ' | Q=' + d.pq + (d.uph ? ' [HOLD]' : '');
    if(d.hst !== undefined){
      const curHst = d.hdet ? 1 : d.hst;
      if(curHst === 2 && prevHallWsState !== 2 && !lastHallTblStr) loadConfig();
      prevHallWsState = curHst;
      renderHallStatus(curHst, d.herr, null);
    }
    if(d.heap !== undefined){
      document.getElementById('vHeap').textContent = d.heap;
      const camStr = d.cok ? ((d.cfps||0).toFixed(1)+'fps Q'+d.cq) : (d.cerr === 262 ? 'なし(AtomS3R)' : 'ERR');
      document.getElementById('tSys').textContent = 'CAM ' + camStr + ' | Heap ' + d.heap + 'KB (min ' + (d.mheap||0) + 'KB)';
    }

    mode = d.mode || 0;
    cut = !!d.cut;
    document.getElementById('btnMode').textContent = 'MODE: ' + MODES[mode];
    const bCut = document.getElementById('btnCut');
    bCut.textContent = cut ? 'CUT: ON!' : 'CUT: OFF';
    bCut.className = cut ? 'btn cut-on' : 'btn';

    setDot('dVesc', d.brg ? 'warn' : (d.vok ? 'ok' : 'err'));
    setDot('dNet', d.wst === 2 ? 'ok' : (d.wst === 1 ? 'warn' : 'err'));
    document.getElementById('vNet').textContent = d.wst === 2 ? 'STA' : (d.wst === 1 ? 'AP' : 'OFF');
    setDot('dGps', d.gfix ? 'ok' : 'warn');
    document.getElementById('vSat').textContent = d.sat;
    if(d.upm !== undefined){ cloudMode = d.upm; updateCloudBtn(cloudMode, d.upa); }
    if(rpackMeasActive && d.vok && typeof d.ib === 'number' && typeof d.vb === 'number'){
      ingestRpackSample(d.ib, d.vb);
    }
    if(cloudMode === 2){ setDot('dPit', ''); document.getElementById('vPit').textContent = 'OFF'; }
    else if(d.uph){ setDot('dPit', 'warn'); document.getElementById('vPit').textContent = 'HOLD'; }
    else if(!d.upa && d.pq === 0){ setDot('dPit', ''); document.getElementById('vPit').textContent = 'IDLE(' + d.psent + ')'; }
    else { setDot('dPit', d.pok ? 'ok' : 'warn'); document.getElementById('vPit').textContent = d.psent + '/' + d.ptot; }

    const al = document.getElementById('alertBar');
    let msg = '';
    if(d.vb > highVoltWarn) msg = 'OVER VOLTAGE WARNING: ' + d.vb.toFixed(1) + 'V (MAX 60V!)';
    else if(d.hdet) msg = 'HALL SENSOR DETECTING... (約10秒・車輪回転中)';
    else if(d.brg) msg = 'VESC TOOL TCP BRIDGE ACTIVE (:65102)';
    else if(d.vok && d.vb < lowVoltWarn) msg = 'LOW BATTERY: ' + d.vb.toFixed(1) + 'V';
    else if(d.tf > 70.0) msg = 'ESC OVER TEMP: ' + d.tf.toFixed(1) + '℃';
    else if(d.flt > 0) msg = 'VESC FAULT CODE: ' + d.flt;
    else if(d.brka) msg = 'BREAKER ASSIST: 制限中 (' + Math.round(brkPct) + '%)';
    al.style.display = msg ? 'block' : 'none';
    al.textContent = msg;
  };
}

let rpackMeasActive = false, rpackPts = [], lastEstRpack = null;
function toggleRpackMeas(){
  rpackMeasActive = !rpackMeasActive;
  const btn = document.getElementById('btnRpackMeas');
  const st = document.getElementById('rpSt');
  if(rpackMeasActive){
    if(rpackPts.length === 0 && st){ st.textContent = '計測中: 負荷(ΔI≧2A)を2〜3回掛けてください'; st.style.color = 'var(--warn)'; }
    if(btn){ btn.textContent = '計測停止'; btn.className = 'btn err'; }
  } else {
    if(btn){ btn.textContent = '計測開始'; btn.className = 'btn active'; }
    if(st && rpackPts.length < 5){ st.textContent = '停止 (サンプル不足)'; st.style.color = 'var(--muted)'; }
  }
}
function clearRpackMeas(){
  rpackPts = []; lastEstRpack = null;
  ['rpEst','rpCell','rpVocv','rpR2'].forEach(id => document.getElementById(id).textContent = '--');
  document.getElementById('rpN').textContent = '0';
  document.getElementById('rpDi').textContent = '0.0';
  const st = document.getElementById('rpSt');
  st.textContent = rpackMeasActive ? '計測中: 負荷を掛けてください' : 'クリア済';
  st.style.color = 'var(--muted)';
  document.getElementById('btnRpackApply').disabled = true;
  drawRpackChart(null);
}
function ingestRpackSample(ib, vb){
  if(vb < 15.0 || ib < -0.05) return;
  rpackPts.push({ i: Math.max(0, ib), v: vb });
  if(rpackPts.length > 300) rpackPts.shift();
  const n = rpackPts.length;
  document.getElementById('rpN').textContent = String(n);
  let minI = Infinity, maxI = -Infinity, sx = 0, sy = 0;
  for(const p of rpackPts){ if(p.i < minI) minI = p.i; if(p.i > maxI) maxI = p.i; sx += p.i; sy += p.v; }
  const di = maxI - minI;
  document.getElementById('rpDi').textContent = di.toFixed(1);
  if(n < 5 || di < 0.5){
    document.getElementById('rpSt').textContent = '計測中: 負荷差(ΔI≧2A)を増やしてください';
    document.getElementById('rpSt').style.color = 'var(--warn)';
    drawRpackChart(null);
    return;
  }
  const mx = sx / n, my = sy / n;
  let sxx = 0, sxy = 0, syy = 0;
  for(const p of rpackPts){ const dx = p.i - mx, dy = p.v - my; sxx += dx*dx; sxy += dx*dy; syy += dy*dy; }
  if(sxx <= 1e-6){ drawRpackChart(null); return; }
  const r = -sxy / sxx, vocv = my + r * mx;
  const r2 = (syy > 1e-6) ? Math.max(0, Math.min(1, (sxy*sxy)/(sxx*syy))) : 0;
  document.getElementById('rpEst').textContent = r > 0 ? r.toFixed(3) : '--';
  document.getElementById('rpCell').textContent = r > 0 ? ((r / 40.0) * 1000.0).toFixed(1) : '--';
  document.getElementById('rpVocv').textContent = vocv.toFixed(2);
  document.getElementById('rpR2').textContent = r2.toFixed(3);
  const st = document.getElementById('rpSt');
  const valid = (r >= 0.05 && r <= 10.0 && di >= 1.5);
  lastEstRpack = valid ? r : null;
  document.getElementById('btnRpackApply').disabled = !valid;
  if(valid && r2 >= 0.80 && di >= 2.0){ st.textContent = '計測良好 (反映可)'; st.style.color = 'var(--ok)'; }
  else if(valid){ st.textContent = '参考値 (負荷をもう少し掛けると精度向上)'; st.style.color = 'var(--warn)'; }
  else { st.textContent = '負荷不足または範囲外'; st.style.color = 'var(--err)'; }
  drawRpackChart({ r, vocv });
}
function drawRpackChart(fit){
  const cv = document.getElementById('chRpack');
  if(!cv) return;
  const dpr = window.devicePixelRatio || 1;
  const w = cv.clientWidth || 300, h = cv.clientHeight || 130;
  if(cv.width !== Math.round(w*dpr) || cv.height !== Math.round(h*dpr)){ cv.width = Math.round(w*dpr); cv.height = Math.round(h*dpr); }
  const ctx = cv.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  ctx.fillStyle = '#0b0f14'; ctx.fillRect(0, 0, w, h);
  const padL = 40, padR = 12, padT = 10, padB = 20;
  const pw = Math.max(10, w - padL - padR), ph = Math.max(10, h - padT - padB);
  if(rpackPts.length === 0){
    ctx.fillStyle = '#64748b'; ctx.font = '11px monospace';
    ctx.fillText('I_bat [A] vs V_bat [V] 散布図 (計測開始でプロット)', padL, h/2);
    return;
  }
  let minI = 0, maxI = 2, minV = Infinity, maxV = -Infinity;
  for(const p of rpackPts){ if(p.i > maxI) maxI = p.i; if(p.v < minV) minV = p.v; if(p.v > maxV) maxV = p.v; }
  maxI = Math.ceil(maxI * 1.1 * 10) / 10;
  const vPad = Math.max(0.5, (maxV - minV) * 0.15);
  minV -= vPad; maxV += vPad;
  const xOf = (i) => padL + (i - minI) / Math.max(0.1, maxI - minI) * pw;
  const yOf = (v) => padT + (1 - (v - minV) / Math.max(0.1, maxV - minV)) * ph;
  ctx.strokeStyle = '#1f2937'; ctx.lineWidth = 1;
  ctx.beginPath(); ctx.moveTo(padL, padT); ctx.lineTo(padL, padT+ph); ctx.lineTo(padL+pw, padT+ph); ctx.stroke();
  ctx.fillStyle = '#94a3b8'; ctx.font = '10px monospace';
  ctx.fillText(maxV.toFixed(1)+'V', 2, padT+8);
  ctx.fillText(minV.toFixed(1)+'V', 2, padT+ph);
  ctx.fillText('0A', padL, h-4);
  ctx.fillText(maxI.toFixed(1)+'A', padL+pw-26, h-4);
  ctx.fillStyle = 'rgba(56,189,248,0.75)';
  for(const p of rpackPts){ ctx.beginPath(); ctx.arc(xOf(p.i), yOf(p.v), 2.3, 0, Math.PI*2); ctx.fill(); }
  if(fit && fit.r > 0){
    ctx.strokeStyle = '#a78bfa'; ctx.lineWidth = 2;
    ctx.beginPath(); ctx.moveTo(xOf(0), yOf(fit.vocv)); ctx.lineTo(xOf(maxI), yOf(fit.vocv - fit.r * maxI)); ctx.stroke();
  }
}
async function applyMeasuredRpack(){
  if(lastEstRpack === null) return;
  const val = Math.round(lastEstRpack * 100) / 100;
  const st = document.getElementById('rpSt');
  try{
    const r = await fetch('/api/breaker', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({ rpack: val })});
    const j = await r.json();
    if(j.ok){
      document.getElementById('cRpack').value = val.toFixed(2);
      if(st){ st.textContent = 'R_pack = ' + val.toFixed(2) + ' Ω を即時保存しました'; st.style.color = 'var(--ok)'; }
    } else if(st){ st.textContent = '保存失敗'; st.style.color = 'var(--err)'; }
  }catch(e){
    if(st){ st.textContent = '通信エラー'; st.style.color = 'var(--err)'; }
  }
}

if(location.hash === '#tools') switchTab('tools');
loadConfig();
connectWs();
</script>
</body>
</html>
)rawliteral";
