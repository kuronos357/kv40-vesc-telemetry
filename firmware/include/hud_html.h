#pragma once
#include <pgmspace.h>

// 車載スマホ用 純粋ライダーHUD (SoftAP 192.168.4.1 既定・オフライン完結)
// 設定ボタン(⚙)およびテスト・開発系操作を廃し、接続先Wi-Fi設定のみ下部NET/SSIDタップで開く
static const char HUD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ja">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<link rel="icon" type="image/png" href="/icon-rider.png">
<link rel="apple-touch-icon" href="/icon-rider.png">
<link rel="manifest" href="/manifest.json">
<title>KV-40 RIDER HUD</title>
<style>
:root{
  --bg:#0b0f14; --panel:#131a24; --border:#233042;
  --text:#e6edf5; --muted:#7f93ad;
  --ok:#22c55e; --warn:#f59e0b; --err:#ef4444; --accent:#38bdf8; --eva:#ff9800;
}
*{box-sizing:border-box;margin:0;padding:0;user-select:none;-webkit-user-select:none;}
input,select,textarea{user-select:text;-webkit-user-select:text;}
html,body{width:100%;height:100%;background:var(--bg);color:var(--text);font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;overflow:hidden;touch-action:manipulation;}
#appRoot{position:fixed;left:50%;top:50%;width:100vw;height:100vh;--rw:800px;--rh:480px;transform:translate(-50%,-50%);background:var(--bg);overflow:hidden;}
.wrap{display:grid;grid-template-columns:42% minmax(0,1fr);width:100%;height:100%;gap:6px;padding:6px;}
.left{display:flex;flex-direction:column;gap:6px;min-height:0;min-width:0;overflow:hidden;}
.cam-box{position:relative;flex:1;min-height:0;background:#000;border:1px solid var(--border);border-radius:10px;overflow:hidden;display:flex;align-items:center;justify-content:center;}
.cam-box img{width:100%;height:100%;object-fit:cover;transition:transform .15s;}
.cam-tag{position:absolute;top:6px;left:8px;background:rgba(0,0,0,.6);padding:2px 7px;border-radius:5px;font-size:11px;color:var(--accent);font-weight:700;font-family:monospace;z-index:3;}
.cam-btns{position:absolute;top:6px;right:8px;display:flex;gap:4px;z-index:3;}
.cam-qbtn{background:rgba(19,26,36,.82);color:var(--text);border:1px solid var(--border);border-radius:5px;padding:2px 8px;font-size:11px;font-weight:700;cursor:pointer;}
.cam-qbtn:active{opacity:.7;}
.alert-banner{position:absolute;top:10px;left:50%;transform:translateX(-50%);max-width:90%;background:rgba(239,68,68,.94);color:#fff;padding:6px 14px;border-radius:8px;font-size:13px;font-weight:800;text-align:center;display:none;z-index:60;box-shadow:0 4px 14px rgba(0,0,0,.5);}
.alert-banner.warn{background:rgba(245,158,11,.95);color:#0b0f14;}
#appRoot.cam-off .wrap{grid-template-columns:minmax(0,1fr);grid-template-rows:minmax(0,1fr) auto;gap:5px;padding:5px;}
#appRoot.cam-off .right{order:1;grid-template-rows:minmax(0,44%) minmax(0,1fr) auto;gap:5px;}
#appRoot.cam-off .left{order:2;flex-direction:row;align-items:stretch;}
#appRoot.cam-off .cam-box{display:none;}
#appRoot.cam-off .ctrl-bar{flex:1;min-width:0;}
#appRoot.cam-off .btn{padding:6px 4px;font-size:11px;}
#appRoot.cam-off .g-num{font-size:clamp(18px,calc(var(--rh) * 0.062),36px);}
#appRoot.cam-off .g-unit{font-size:clamp(9px,calc(var(--rh) * 0.025),12px);}
#appRoot.cam-off .g-lbl{font-size:clamp(10px,calc(var(--rh) * 0.028),13px);}
#appRoot.cam-off .g-sub{font-size:clamp(9px,calc(var(--rh) * 0.025),12px);}
#appRoot.cam-off .big-num{font-size:clamp(20px,calc(var(--rh) * 0.075),42px);}
#appRoot.cam-off .big-head,#appRoot.cam-off .big-sub{font-size:clamp(10px,calc(var(--rh) * 0.028),13px);}
#appRoot.cam-off.tight-h .big-grid{grid-template-columns:repeat(4,minmax(0,1fr));grid-template-rows:minmax(0,1fr);}
#appRoot.cam-off.tight-h .big-card{padding:5px 8px;}
#appRoot.cam-off.tight-h .big-num{font-size:clamp(18px,calc(var(--rh) * 0.068),32px);}
#appRoot.cam-off.tight-h .status-bar{padding:3px 7px;font-size:10px;}
.ctrl-bar{display:grid;grid-template-columns:repeat(5,minmax(0,1fr));gap:5px;}
.btn{background:var(--panel);color:var(--text);border:1px solid var(--border);border-radius:8px;padding:8px 3px;font-size:10.5px;font-weight:700;cursor:pointer;text-align:center;touch-action:none;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;}
.btn:active{opacity:.7;}
.btn.active{border-color:var(--accent);color:var(--accent);background:#102536;}
.btn.grd-on{border-color:var(--ok);color:var(--ok);background:#0d2115;}
.btn.lrn-on{border-color:var(--warn);color:var(--warn);background:#24190a;}
.btn.cut-on{background:var(--err);border-color:#ff7b7b;color:#fff;}

.right{display:grid;grid-template-rows:minmax(0,45%) minmax(0,1fr) auto;gap:6px;min-height:0;min-width:0;overflow:hidden;}
.gauges{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:6px;min-height:0;min-width:0;}
.g-card{background:var(--panel);border:1px solid var(--border);border-radius:10px;display:flex;flex-direction:column;align-items:center;justify-content:space-between;position:relative;padding:4px 3px;min-height:0;min-width:0;overflow:hidden;}
.g-ring{position:relative;flex:1 1 0;min-height:0;width:100%;display:flex;align-items:center;justify-content:center;overflow:hidden;}
.g-ring svg{height:100%;max-height:100%;width:auto;max-width:100%;aspect-ratio:1/1;display:block;}
.g-bg{fill:none;stroke:#1e2a3a;stroke-width:10;}
.g-fg{fill:none;stroke:var(--accent);stroke-width:10;stroke-linecap:round;transform:rotate(-90deg);transform-origin:50% 50%;transition:stroke-dashoffset .18s linear,stroke .2s;}
.g-val{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;text-align:center;pointer-events:none;}
.g-num{font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:clamp(15px,calc(var(--rh) * 0.052),28px);font-weight:800;line-height:1;}
.g-unit{font-size:clamp(8px,calc(var(--rh) * 0.022),10px);color:var(--muted);}
.g-lbl{font-size:clamp(9px,calc(var(--rh) * 0.024),11px);color:var(--muted);font-weight:700;line-height:1.1;flex-shrink:0;}
.g-sub{font-size:clamp(9px,calc(var(--rh) * 0.023),10.5px);font-family:monospace;color:var(--warn);line-height:1.1;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;max-width:100%;flex-shrink:0;}

.big-grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));grid-template-rows:repeat(2,minmax(0,1fr));gap:6px;min-height:0;min-width:0;}
.big-card{background:var(--panel);border:1px solid var(--border);border-radius:10px;padding:5px 9px;display:flex;flex-direction:column;justify-content:space-between;min-height:0;min-width:0;overflow:hidden;}
.big-head{display:flex;justify-content:space-between;align-items:center;gap:4px;font-size:clamp(9.5px,calc(var(--rh) * 0.024),11.5px);color:var(--muted);font-weight:700;white-space:nowrap;overflow:hidden;}
.big-num{font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:clamp(18px,calc(var(--rh) * 0.068),34px);font-weight:900;color:var(--eva);letter-spacing:.5px;line-height:1.05;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;}
.big-num span{font-size:clamp(10px,calc(var(--rh) * 0.028),13px);color:var(--muted);margin-left:3px;font-weight:600;}
.big-sub{font-size:clamp(9.5px,calc(var(--rh) * 0.024),11px);color:var(--text);font-family:monospace;opacity:.88;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;}
.thr-bar{position:relative;height:6px;background:#0b0f14;border:1px solid var(--border);border-radius:4px;overflow:hidden;margin:1px 0;flex-shrink:0;}
.thr-fill{height:100%;width:0%;background:var(--ok);transition:width .1s linear,background .15s;}
.brk-mark{position:absolute;top:0;bottom:0;width:2px;background:#e6edf5;left:95%;opacity:.85;pointer-events:none;}
.brk-row{display:flex;align-items:center;justify-content:space-between;gap:4px;}
.brk-adj{display:inline-flex;align-items:center;gap:3px;flex-shrink:0;}
.brk-btn{background:#0b0f14;color:var(--text);border:1px solid var(--border);border-radius:5px;padding:1px 6px;font-size:11px;font-weight:800;cursor:pointer;line-height:1.2;touch-action:manipulation;}
.brk-btn:active{border-color:var(--accent);color:var(--accent);}

.status-bar{background:var(--panel);border:1px solid var(--border);border-radius:10px;padding:4px 8px;display:flex;align-items:center;justify-content:space-between;gap:6px;font-size:11px;font-family:monospace;min-height:0;min-width:0;overflow:hidden;}
.leds{display:flex;gap:8px;align-items:center;flex-wrap:wrap;}
.led{display:inline-flex;align-items:center;gap:4px;font-weight:700;white-space:nowrap;}
.wifi-list{display:flex;flex-wrap:wrap;gap:4px;margin-top:6px;max-height:120px;overflow-y:auto;}
.wifi-chip{background:#102536;color:var(--text);border:1px solid var(--border);border-radius:6px;padding:4px 8px;font-size:11px;font-family:monospace;cursor:pointer;}
.wifi-chip:active{border-color:var(--accent);}
.dot{width:9px;height:9px;border-radius:50%;background:#475569;display:inline-block;}
.dot.ok{background:var(--ok);box-shadow:0 0 6px var(--ok);}
.dot.warn{background:var(--warn);box-shadow:0 0 6px var(--warn);}
.dot.err{background:var(--err);box-shadow:0 0 6px var(--err);}
.modal{position:absolute;inset:0;background:rgba(0,0,0,.78);display:none;align-items:center;justify-content:center;z-index:99;padding:10px;}
.modal.open{display:flex;}
.m-box{background:var(--panel);border:1px solid var(--border);border-radius:12px;padding:14px;width:100%;max-width:420px;max-height:92%;overflow-y:auto;}
.m-box h3{font-size:14px;margin-bottom:8px;color:var(--accent);}
.m-col{display:flex;flex-direction:column;gap:8px;font-size:12px;}
.m-box label{display:flex;flex-direction:column;gap:3px;color:var(--muted);}
.m-box input{background:#0b0f14;border:1px solid var(--border);color:var(--text);padding:7px 9px;border-radius:6px;font-size:13px;}
.m-act{display:flex;gap:8px;justify-content:flex-end;margin-top:10px;}
</style>
</head>
<body>
<div id="appRoot">
<div id="alert" class="alert-banner"></div>
<div class="wrap">
  <div class="left">
    <div class="cam-box">
      <img id="cam" alt="REAR CAM 130°">
      <div id="camTag" class="cam-tag">REAR 130°</div>
      <div class="cam-btns">
        <button id="camRotBtn" class="cam-qbtn" onclick="cycleCamRot()" title="カメラ映像を90°回転">↻0°</button>
        <button id="camQBtn" class="cam-qbtn" onclick="cycleCamQ()">Q: AUTO</button>
      </div>
    </div>
    <div class="ctrl-bar">
      <button class="btn active" id="btnMode" onclick="cycleMode()">MODE: ECO</button>
      <button class="btn" id="btnBrk" onclick="toggleBrkMode()">BRK: OFF</button>
      <button class="btn" id="btnCut" onclick="toggleCut()">CUT: OFF</button>
      <button class="btn" id="btnCam" onclick="toggleCam()">CAM: ON</button>
      <button class="btn" onclick="resetTrip()">RST</button>
    </div>
  </div>

  <div class="right">
    <div class="gauges">
      <div class="g-card">
        <div class="g-ring">
          <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcSpd" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
          <div class="g-val"><div id="vSpd" class="g-num">0.0</div><div class="g-unit">km/h</div></div>
        </div>
        <div class="g-lbl">SPEED</div>
        <div id="vGpsSpd" class="g-sub">GPS 0.0</div>
      </div>
      <div class="g-card">
        <div class="g-ring">
          <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcPwr" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
          <div class="g-val"><div id="vPwr" class="g-num">0</div><div class="g-unit">W</div></div>
        </div>
        <div class="g-lbl">POWER</div>
        <div id="vDPwr" class="g-sub">Δ0W/s</div>
      </div>
      <div class="g-card">
        <div class="g-ring">
          <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcVbat" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
          <div class="g-val"><div id="vVbat" class="g-num">0.0</div><div class="g-unit">V</div></div>
        </div>
        <div class="g-lbl">BATT V</div>
        <div id="vSoc" class="g-sub">100%</div>
      </div>
      <div class="g-card">
        <div class="g-ring">
          <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcIbat" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
          <div class="g-val"><div id="vIbat" class="g-num">0.0</div><div class="g-unit">A</div></div>
        </div>
        <div class="g-lbl">BATT A</div>
        <div id="vDIbat" class="g-sub">Δ0.0A/s</div>
      </div>
    </div>

    <div class="big-grid">
      <div class="big-card">
        <div class="big-head"><span>TOTAL ENERGY</span><span id="vEff">0.0 Wh/km</span></div>
        <div class="big-num"><b id="vWh">0.00</b><span>Wh</span></div>
        <div class="big-sub">TOTAL Ah: <b id="vAh">0.000</b> Ah</div>
      </div>
      <div class="big-card">
        <div class="big-head"><span>MOTOR DRIVE</span><span id="vDuty">DUTY 0%</span></div>
        <div class="big-num"><b id="vImot">0.0</b><span>A</span></div>
        <div class="big-sub">Vm <b id="vVmot">0.0</b>V | SYS EFF <b id="vSysEff" style="color:var(--muted)">--%</b></div>
      </div>
      <div class="big-card">
        <div class="big-head"><span>TRIP DISTANCE</span><span id="vElap">00:00</span></div>
        <div class="big-num"><b id="vDist">0.00</b><span>km</span></div>
        <div class="big-sub">TIME: <b id="vClock">--:--:--</b></div>
      </div>
      <div class="big-card">
        <div class="big-head"><span>ESC / BRK</span><span id="vThr" style="color:var(--accent)">THR 0%</span></div>
        <div class="big-num"><b id="vTemp">0.0</b><span>℃</span></div>
        <div class="thr-bar" title="スロットル開度"><div id="thrFill" class="thr-fill"></div></div>
        <div class="thr-bar" title="ブレーカ負荷 (白線=自動制限発動位置)"><div id="brkFill" class="thr-fill"></div><div id="brkMark" class="brk-mark"></div></div>
        <div class="big-sub brk-row"><span>BRK <b id="vBrk" style="color:var(--ok)">0%</b> | F:<b id="vFault">0</b></span><span class="brk-adj"><button type="button" class="brk-btn" onclick="stepBrkSafe(-5)">-</button><b id="vBrkS">95</b>%<button type="button" class="brk-btn" onclick="stepBrkSafe(5)">+</button></span></div>
      </div>
    </div>

    <div class="status-bar">
      <div class="leds">
        <span class="led"><i id="dWs" class="dot"></i>WS</span>
        <span id="ledNet" class="led" style="cursor:pointer;" onclick="openWifi()" title="接続先LAN設定"><i id="dNet" class="dot"></i>NET:<b id="vNet">--</b></span>
        <span class="led"><i id="dVesc" class="dot"></i>VESC</span>
        <span class="led"><i id="dGps" class="dot"></i>GPS:<b id="vSat">0</b></span>
        <span class="led"><i id="dPit" class="dot"></i>PIT:<b id="vPit">IDLE</b></span>
      </div>
      <div style="display:flex;align-items:center;gap:6px;">
        <button id="btnRot" class="btn" style="padding:3px 7px;font-size:11px;" onclick="cycleRot()">↻AUTO</button>
        <div style="display:flex;flex-direction:column;align-items:flex-end;line-height:1.1;cursor:pointer;" onclick="openWifi()" title="接続先LANを変更">
          <span id="vSsid" style="font-size:10px;color:var(--accent);max-width:130px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">--</span>
          <span id="vIp" style="font-size:10px;color:var(--muted);">--</span>
        </div>
      </div>
    </div>
  </div>
</div>

<div id="wifiModal" class="modal" onclick="if(event.target===this)closeWifi()">
  <div class="m-box">
    <h3>接続先 LAN (Wi-Fi) 設定</h3>
    <div id="cNetInfo" style="background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:6px 8px;margin-bottom:8px;font-size:11px;font-family:monospace;color:var(--muted);line-height:1.45;">接続情報取得中...</div>
    <div class="m-col">
      <label>接続先 SSID (2.4GHz ルーター / テザリング)<input id="cSsid" type="text" autocomplete="off" autocorrect="off" autocapitalize="off" spellcheck="false"></label>
      <label>パスワード<input id="cPass" type="text" autocomplete="off" autocorrect="off" autocapitalize="off" spellcheck="false"></label>
      <div style="background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:8px;">
        <div style="display:flex;gap:6px;">
          <button id="btnWifiScan" type="button" class="btn" style="flex:1;padding:6px;" onclick="scanWifi()">2.4GHzスキャン</button>
          <button id="btnWifiConn" type="button" class="btn active" style="flex:1;padding:6px;" onclick="connectWifiNow()">保存して接続</button>
        </div>
        <div id="cWifiSt" style="font-family:monospace;font-size:11px;color:var(--muted);margin-top:6px;">AP (KV40-HUD) は常時維持されます</div>
        <div id="cWifiList" class="wifi-list"></div>
      </div>
    </div>
    <div class="m-act">
      <button type="button" class="btn" style="padding:6px 14px;" onclick="closeWifi()">閉じる</button>
    </div>
  </div>
</div>
</div>

<script>
const C = 301.6;
const MODES = ['ECO', 'NORM', 'FULL'];
const CAM_MODES = ['AUTO', 'HIGH', 'LITE', 'MAN'];
const ROT_LABELS = ['AUTO', '0°', '90°', '180°', '270°'];
let ws = null, camOn = true, camFallback = false, camTimer = null, mode = 0, brkOn = false, brkSafePct = 95, camMode = 0, cloudMode = 0, cut = false, startMs = Date.now(), lowVoltWarn = 42.0, highVoltWarn = 56.5;
let rotMode = 0, rotLocalOverridden = false, camRot = 0;
try {
  const savedRot = localStorage.getItem('kv40_rot');
  if(savedRot !== null){
    rotMode = Math.max(0, Math.min(4, parseInt(savedRot, 10) || 0));
    rotLocalOverridden = true;
  }
  const savedCamRot = localStorage.getItem('kv40_cam_rot');
  if(savedCamRot !== null){
    camRot = [0, 90, 180, 270].includes(parseInt(savedCamRot, 10)) ? parseInt(savedCamRot, 10) : 0;
  }
} catch(e){}
const camEl = document.getElementById('cam');

function applyCamRot(){
  if(!camEl) return;
  const swap = (camRot === 90 || camRot === 270);
  const box = camEl.parentElement;
  if(box && swap){
    const bw = box.clientWidth || 320, bh = box.clientHeight || 240;
    camEl.style.width = bh + 'px';
    camEl.style.height = bw + 'px';
  } else {
    camEl.style.width = '100%';
    camEl.style.height = '100%';
  }
  camEl.style.transform = 'scaleX(-1) rotate(' + camRot + 'deg)';
  const b = document.getElementById('camRotBtn');
  if(b) b.textContent = '↻' + camRot + '°';
}
function cycleCamRot(){
  camRot = (camRot + 90) % 360;
  try { localStorage.setItem('kv40_cam_rot', String(camRot)); } catch(e){}
  applyCamRot();
}

function applyRotation(){
  const root = document.getElementById('appRoot');
  if(!root) return;
  const vv = window.visualViewport;
  const W = Math.round((vv ? vv.width : window.innerWidth) || document.documentElement.clientWidth || 800);
  const H = Math.round((vv ? vv.height : window.innerHeight) || document.documentElement.clientHeight || 480);
  let deg = 0;
  if(rotMode === 0) deg = (H > W) ? 90 : 0;
  else if(rotMode === 1) deg = 0;
  else if(rotMode === 2) deg = 90;
  else if(rotMode === 3) deg = 180;
  else if(rotMode === 4) deg = 270;
  const swap = (deg === 90 || deg === 270);
  const rw = swap ? H : W;
  const rh = swap ? W : H;
  root.style.width  = rw + 'px';
  root.style.height = rh + 'px';
  root.style.setProperty('--rw', rw + 'px');
  root.style.setProperty('--rh', rh + 'px');
  root.classList.toggle('tight-h', rh < 440 && (rw / Math.max(1, rh)) > 1.45);
  root.style.transform = deg === 0 ? 'translate(-50%,-50%)' : ('translate(-50%,-50%) rotate(' + deg + 'deg)');
  const b = document.getElementById('btnRot');
  if(b) b.textContent = '↻' + (ROT_LABELS[rotMode] || 'AUTO');
}
function cycleRot(){
  rotMode = (rotMode + 1) % 5;
  rotLocalOverridden = true;
  try { localStorage.setItem('kv40_rot', String(rotMode)); } catch(e){}
  applyRotation();
  applyCamRot();
}
window.addEventListener('resize', () => { applyRotation(); applyCamRot(); });
if(window.visualViewport) window.visualViewport.addEventListener('resize', () => { applyRotation(); applyCamRot(); });
window.addEventListener('orientationchange', () => setTimeout(() => { applyRotation(); applyCamRot(); }, 120));
applyRotation();
applyCamRot();

function nextSnap(){
  if(!camOn || !camFallback) return;
  camEl.src = '/jpg?t=' + Date.now();
}
camEl.onload = () => {
  if(camTimer){ clearTimeout(camTimer); camTimer = null; }
  if(camOn && camFallback) setTimeout(nextSnap, 60);
};
camEl.onerror = () => {
  if(!camOn) return;
  if(!camFallback){
    camFallback = true;
    nextSnap();
  } else {
    setTimeout(nextSnap, 500);
  }
};
function startCam(){
  camFallback = false;
  camEl.src = 'http://' + location.hostname + ':81/stream?t=' + Date.now();
  if(camTimer) clearTimeout(camTimer);
  camTimer = setTimeout(() => {
    if(camOn && camEl.naturalWidth === 0){
      camFallback = true;
      nextSnap();
    }
  }, 3000);
}
function toggleCam(){
  camOn = !camOn;
  document.getElementById('btnCam').textContent = camOn ? 'CAM: ON' : 'CAM: OFF';
  document.getElementById('appRoot').classList.toggle('cam-off', !camOn);
  if(camOn) startCam(); else { if(camTimer) clearTimeout(camTimer); camEl.src = ''; }
}
function setArc(id, val, max, color){
  const el = document.getElementById(id);
  const r = Math.max(0, Math.min(1, val / max));
  el.style.strokeDashoffset = (C * (1 - r)).toFixed(1);
  if(color) el.style.stroke = color;
}
function setDot(id, cls){ document.getElementById(id).className = 'dot ' + cls; }
function sendCmd(obj){ if(ws && ws.readyState === 1) ws.send(JSON.stringify(obj)); }
function cycleMode(){ mode = (mode + 1) % 3; sendCmd({cmd:'mode', val:mode}); }
function toggleBrkMode(){
  brkOn = !brkOn;
  sendCmd({cmd:'brk_mode', val:brkOn ? 1 : 0});
  const bb = document.getElementById('btnBrk');
  if(bb){ bb.textContent = brkOn ? 'BRK: ON' : 'BRK: OFF'; bb.className = brkOn ? 'btn grd-on' : 'btn'; }
}
function stepBrkSafe(delta){
  brkSafePct = Math.max(50, Math.min(125, Math.round(brkSafePct + delta)));
  const vs = document.getElementById('vBrkS');
  const bm = document.getElementById('brkMark');
  if(vs) vs.textContent = String(brkSafePct);
  if(bm) bm.style.left = Math.min(100, brkSafePct) + '%';
  sendCmd({cmd:'brk_safety', val:brkSafePct / 100.0});
}
function cycleCamQ(){
  camMode = (camMode + 1) % 3;
  document.getElementById('camQBtn').textContent = 'Q: ' + CAM_MODES[camMode];
  sendCmd({cmd:'cam_mode', val:camMode});
}
function toggleCut(){ cut = !cut; sendCmd({cmd:'cut', val:cut ? 1 : 0}); }
function resetTrip(){ startMs = Date.now(); sendCmd({cmd:'reset_trip'}); }

async function openWifi(){
  try{
    const r = await fetch('/api/config');
    const c = await r.json();
    document.getElementById('cSsid').value = c.ssid || '';
    document.getElementById('cPass').value = c.pass || '';
    const netEl = document.getElementById('cNetInfo');
    if(netEl){
      const staLine = c.staConnected
        ? ('STA: ' + (c.staSsid || '--') + ' (' + (c.staIp || '--') + ' ' + (c.staRssi ?? 0) + 'dBm)')
        : 'STA: 未接続';
      const apLine = 'AP: ' + (c.apSsid || 'KV40-HUD') + ' (' + (c.apIp || '192.168.4.1') + ' / ' + (c.apClients ?? 0) + '台)';
      netEl.textContent = staLine + ' | ' + apLine;
    }
    loadCachedWifi();
  }catch(e){}
  document.getElementById('wifiModal').classList.add('open');
}
function closeWifi(){ document.getElementById('wifiModal').classList.remove('open'); }
function renderWifiList(nets){
  const lst = document.getElementById('cWifiList');
  const st  = document.getElementById('cWifiSt');
  if(!lst) return;
  lst.innerHTML = '';
  if(!Array.isArray(nets) || !nets.length) return;
  nets.forEach(n => {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = 'wifi-chip';
    b.textContent = n.ssid + ' (' + n.rssi + 'dBm ch' + n.ch + ')';
    b.onclick = () => {
      document.getElementById('cSsid').value = n.ssid;
      if(st){ st.style.color = 'var(--accent)'; st.textContent = '選択: ' + n.ssid + ' (パスワード確認後に接続)'; }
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
      const st = document.getElementById('cWifiSt');
      if(st){ st.style.color = 'var(--muted)'; st.textContent = '検出済 ' + j.nets.length + '件 (タップでSSID入力)'; }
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
        if(st){ st.style.color = 'var(--ok)'; st.textContent = (j.nets ? j.nets.length : 0) + '件検出 (タップでSSID入力)'; }
        break;
      }
      await new Promise(res => setTimeout(res, 700));
    }
  }catch(e){
    if(st){ st.style.color = 'var(--warn)'; st.textContent = 'スキャン一時断: もう一度押すと取得できます'; }
  }
  if(btn) btn.disabled = false;
}
async function connectWifiNow(){
  const ssid = (document.getElementById('cSsid').value || '').trim();
  const pass = document.getElementById('cPass').value || '';
  const btn  = document.getElementById('btnWifiConn');
  const st   = document.getElementById('cWifiSt');
  if(!ssid){ if(st){ st.style.color = 'var(--err)'; st.textContent = 'SSIDを入力してください'; } return; }
  if(btn) btn.disabled = true;
  if(st){ st.style.color = 'var(--warn)'; st.textContent = ssid + ' へ接続要求中...'; }
  try{
    const r = await fetch('/api/wifi/connect', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({ssid, pass})});
    const j = await r.json();
    if(!j.ok){
      if(st){ st.style.color = 'var(--err)'; st.textContent = 'エラー: ' + (j.msg || 'ERR'); }
      if(btn) btn.disabled = false;
      return;
    }
    if(st){ st.style.color = 'var(--warn)'; st.textContent = '保存済。' + ssid + ' への接続確認中...'; }
    let connected = false;
    for(let i = 0; i < 8; i++){
      await new Promise(res => setTimeout(res, 1200));
      try{
        const cr = await fetch('/api/config');
        const c = await cr.json();
        if(c.staConnected && c.staSsid === ssid){
          connected = true;
          if(st){ st.style.color = 'var(--ok)'; st.textContent = '接続成功: ' + c.staSsid + ' (' + c.staIp + ' ' + c.staRssi + 'dBm)'; }
          const netEl = document.getElementById('cNetInfo');
          if(netEl) netEl.textContent = 'STA: ' + c.staSsid + ' (' + c.staIp + ' ' + c.staRssi + 'dBm) | AP: ' + (c.apSsid || 'KV40-HUD') + ' (' + (c.apIp || '192.168.4.1') + ')';
          break;
        }
      }catch(e){}
    }
    if(!connected && st){
      st.style.color = 'var(--warn)';
      st.textContent = '切替実行済: 下部NETランプとSSID表示を確認してください';
    }
  }catch(e){
    if(st){ st.style.color = 'var(--err)'; st.textContent = '送信エラー: 再試行してください'; }
  }
  if(btn) btn.disabled = false;
}

function connectWs(){
  ws = new WebSocket('ws://' + location.hostname + ':82/');
  ws.onopen = () => setDot('dWs', 'ok');
  ws.onclose = () => { setDot('dWs', 'err'); setTimeout(connectWs, 1000); };
  ws.onmessage = (ev) => {
    const d = JSON.parse(ev.data);
    document.getElementById('vSpd').textContent = d.spd.toFixed(1);
    document.getElementById('vGpsSpd').textContent = 'GPS ' + d.gspd.toFixed(1);
    setArc('arcSpd', d.spd, 50, '#38bdf8');

    document.getElementById('vPwr').textContent = Math.round(d.pwr);
    document.getElementById('vDPwr').textContent = 'Δ' + (d.dpwr>=0?'+':'') + Math.round(d.dpwr) + 'W/s';
    setArc('arcPwr', d.pwr, 600, d.pwr > 400 ? '#f59e0b' : '#22c55e');

    if(d.lvw !== undefined) lowVoltWarn = d.lvw;
    if(d.hvw !== undefined) highVoltWarn = d.hvw;
    if(d.hrot !== undefined && !rotLocalOverridden && d.hrot !== rotMode){
      rotMode = d.hrot;
      applyRotation();
    }
    document.getElementById('vVbat').textContent = d.vb.toFixed(1);
    document.getElementById('vSoc').textContent = Math.round(d.soc) + '%';
    const vc = d.vb > highVoltWarn ? '#ef4444' : (d.vb < (lowVoltWarn + 1.0) ? '#f59e0b' : '#22c55e');
    const vMin = lowVoltWarn < 14.0 ? 8.0 : (lowVoltWarn < 28.0 ? 15.0 : 36.0);
    const vSpan = lowVoltWarn < 28.0 ? (32.0 - vMin) : (60.0 - vMin);
    setArc('arcVbat', Math.max(0, d.vb - vMin), Math.max(10.0, vSpan), vc);

    document.getElementById('vIbat').textContent = d.ib.toFixed(1);
    document.getElementById('vDIbat').textContent = 'Δ' + (d.dib>=0?'+':'') + d.dib.toFixed(1) + 'A/s';
    setArc('arcIbat', d.ib, 20, d.ib > 12 ? '#f59e0b' : '#38bdf8');

    document.getElementById('vWh').textContent = d.wh.toFixed(2);
    document.getElementById('vAh').textContent = d.ah.toFixed(3);
    document.getElementById('vEff').textContent = d.dist > 0.05 ? (d.wh / d.dist).toFixed(1) + ' Wh/km' : '-- Wh/km';

    document.getElementById('vImot').textContent = d.im.toFixed(1);
    document.getElementById('vVmot').textContent = d.vm.toFixed(1);
    document.getElementById('vDuty').textContent = 'DUTY ' + Math.round(d.duty * 100) + '%';
    const sysEl = document.getElementById('vSysEff');
    if(sysEl){
      if(typeof d.eta === 'number' && d.eta >= 0){
        sysEl.textContent = d.eta.toFixed(0) + '%';
        sysEl.style.color = d.eta >= 65 ? 'var(--ok)' : (d.eta >= 50 ? 'var(--warn)' : 'var(--err)');
      } else {
        sysEl.textContent = '--%';
        sysEl.style.color = 'var(--muted)';
      }
    }

    document.getElementById('vDist').textContent = d.dist.toFixed(2);
    document.getElementById('vTemp').textContent = d.tf.toFixed(1);
    const thrPct = Math.round((d.thr || 0) * 100);
    const thrV = (d.thrv !== undefined) ? d.thrv : 0;
    document.getElementById('vThr').textContent = 'THR ' + thrPct + '%';
    const tfEl = document.getElementById('thrFill');
    if(tfEl){
      tfEl.style.width = Math.max(0, Math.min(100, thrPct)) + '%';
      tfEl.style.background = thrPct > 85 ? '#ef4444' : (thrPct > 50 ? '#f59e0b' : '#22c55e');
    }
    const brkPct = Math.max(0, Number(d.brk) || 0);
    if(d.brks !== undefined) brkSafePct = Math.max(50, Math.min(125, Math.round(Number(d.brks) || 95)));
    const bfEl = document.getElementById('brkFill');
    const bmEl = document.getElementById('brkMark');
    const vbEl = document.getElementById('vBrk');
    const vsEl = document.getElementById('vBrkS');
    if(bfEl){
      bfEl.style.width = Math.min(100, brkPct) + '%';
      bfEl.style.background = d.brka ? '#ef4444' : (brkPct >= brkSafePct * 0.9 ? '#f59e0b' : '#22c55e');
    }
    if(bmEl) bmEl.style.left = Math.min(100, brkSafePct) + '%';
    if(vbEl){
      vbEl.textContent = Math.round(brkPct) + '%';
      vbEl.style.color = d.brka ? 'var(--err)' : (brkPct >= brkSafePct * 0.9 ? 'var(--warn)' : 'var(--ok)');
    }
    if(vsEl) vsEl.textContent = String(brkSafePct);
    document.getElementById('vFault').textContent = d.flt;

    mode = d.mode || 0;
    cut = !!d.cut;
    document.getElementById('btnMode').textContent = 'MODE: ' + MODES[mode];
    if(d.brkm !== undefined){
      brkOn = (d.brkm !== 0);
      const bb = document.getElementById('btnBrk');
      if(bb){
        bb.textContent = d.brka ? 'BRK: LIM!' : (brkOn ? 'BRK: ON' : 'BRK: OFF');
        bb.className = d.brka ? 'btn cut-on' : (brkOn ? 'btn grd-on' : 'btn');
      }
    }
    const bCut = document.getElementById('btnCut');
    bCut.textContent = cut ? 'CUT: ON!' : 'CUT: OFF';
    bCut.className = cut ? 'btn cut-on' : 'btn';

    setDot('dVesc', d.brg ? 'warn' : (d.vok ? 'ok' : 'err'));
    if(d.wst !== undefined){
      const netEl = document.getElementById('vNet');
      const ledNet = document.getElementById('ledNet');
      if(d.wst === 2){
        setDot('dNet', 'ok');
        if(netEl) netEl.textContent = 'STA';
        if(ledNet) ledNet.title = 'STA: ' + (d.wssid || '--') + ' (' + (d.wip || '--') + ') - タップで接続先LAN変更';
      } else if(d.wst === 1){
        setDot('dNet', 'warn');
        if(netEl) netEl.textContent = 'AP';
        if(ledNet) ledNet.title = 'APのみ稼働 (192.168.4.1) - タップで接続先LAN設定';
      } else {
        setDot('dNet', 'err');
        if(netEl) netEl.textContent = 'OFF';
      }
    }
    setDot('dGps', d.gfix ? 'ok' : 'warn');
    document.getElementById('vSat').textContent = d.sat;
    if(d.upm !== undefined) cloudMode = d.upm;
    if(cloudMode === 2){
      setDot('dPit', '');
      document.getElementById('vPit').textContent = 'OFF';
    } else if(d.uph){
      setDot('dPit', 'warn');
      document.getElementById('vPit').textContent = 'HOLD ' + d.psent + '/' + d.ptot;
    } else if(!d.upa && d.pq === 0){
      setDot('dPit', '');
      document.getElementById('vPit').textContent = 'IDLE(' + d.psent + ')';
    } else {
      setDot('dPit', d.pok ? 'ok' : 'warn');
      document.getElementById('vPit').textContent = d.psent + '/' + d.ptot + (d.pq > 5 ? ' Q:' + d.pq : '');
    }
    const elSsid = document.getElementById('vSsid');
    if(elSsid){
      if(d.wst === 2){
        elSsid.style.color = 'var(--accent)';
        elSsid.textContent = d.wssid || d.ssid || '--';
      } else if(d.wst === 1){
        elSsid.style.color = 'var(--warn)';
        elSsid.textContent = 'AP:' + (d.ssid || 'KV40-HUD');
      } else {
        elSsid.style.color = 'var(--err)';
        elSsid.textContent = 'OFFLINE';
      }
    }
    document.getElementById('vIp').textContent = (d.wst === 2 && d.wip) ? d.wip : location.hostname;
    if(d.cok !== undefined){
      if(d.cm !== undefined){
        camMode = d.cm;
        document.getElementById('camQBtn').textContent = 'Q: ' + (CAM_MODES[camMode] || 'AUTO');
      }
      if(d.cok){
        const tag = (CAM_MODES[camMode] || 'AUTO') + ' ' + (d.cfps||0).toFixed(1) + 'fps Q' + (d.cq||50) + ' ' + (d.ckb||0).toFixed(1) + 'KB';
        document.getElementById('camTag').textContent = tag;
      } else {
        document.getElementById('camTag').textContent = 'CAM ERR: 0x' + (d.cerr>>>0).toString(16);
      }
    }

    const al = document.getElementById('alert');
    let msg = '';
    let isWarn = false;
    if(d.vb > highVoltWarn) msg = 'OVER VOLTAGE WARNING: ' + d.vb.toFixed(1) + 'V (MAX 60V!)';
    else if(d.brg) msg = 'VESC TOOL TCP BRIDGE ACTIVE (:65102)';
    else if(d.vok && d.vb < lowVoltWarn) msg = 'LOW BATTERY: ' + d.vb.toFixed(1) + 'V';
    else if(d.tf > 70.0) msg = 'ESC OVER TEMP: ' + d.tf.toFixed(1) + '℃';
    else if(d.flt > 0) msg = 'VESC FAULT CODE: ' + d.flt;
    else if(d.brka) { msg = 'BREAKER ASSIST: 制限中 (' + Math.round(brkPct) + '%)'; isWarn = true; }
    al.style.display = msg ? 'block' : 'none';
    al.className = isWarn ? 'alert-banner warn' : 'alert-banner';
    al.textContent = msg;
  };
}

setInterval(() => {
  const now = new Date();
  document.getElementById('vClock').textContent = now.toTimeString().slice(0,8);
  const sec = Math.floor((Date.now() - startMs) / 1000);
  document.getElementById('vElap').textContent = String(Math.floor(sec/60)).padStart(2,'0') + ':' + String(sec%60).padStart(2,'0');
}, 1000);

startCam();
connectWs();
</script>
</body>
</html>
)rawliteral";
