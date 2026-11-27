#pragma once
#include <pgmspace.h>

// 車載スマホ用 横持ちHUD制御盤 (iOS Safari / Android Chrome 両対応・オフライン完結)
static const char HUD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ja">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<link rel="manifest" href="/manifest.json">
<title>KV-40 HUD</title>
<style>
:root{
  --bg:#0b0f14; --panel:#131a24; --border:#233042;
  --text:#e6edf5; --muted:#7f93ad;
  --ok:#22c55e; --warn:#f59e0b; --err:#ef4444; --accent:#38bdf8; --eva:#ff9800;
}
*{box-sizing:border-box;margin:0;padding:0;user-select:none;-webkit-user-select:none;}
input,select,textarea{user-select:text;-webkit-user-select:text;}
html,body{width:100%;height:100%;background:var(--bg);color:var(--text);font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;overflow:hidden;touch-action:manipulation;}
#appRoot{position:fixed;left:50%;top:50%;width:100vw;height:100vh;transform:translate(-50%,-50%);background:var(--bg);overflow:hidden;}
.wrap{display:grid;grid-template-columns:42% 58%;width:100%;height:100%;gap:6px;padding:6px;}
.left{display:flex;flex-direction:column;gap:6px;min-height:0;}
.cam-box{position:relative;flex:1;background:#000;border:1px solid var(--border);border-radius:10px;overflow:hidden;display:flex;align-items:center;justify-content:center;}
.cam-box img{width:100%;height:100%;object-fit:cover;}
.cam-box img.mirror{transform:scaleX(-1);}
.cam-tag{position:absolute;top:6px;left:8px;background:rgba(0,0,0,.6);padding:2px 7px;border-radius:5px;font-size:11px;color:var(--accent);font-weight:700;font-family:monospace;}
.cam-qbtn{position:absolute;top:6px;right:8px;background:rgba(19,26,36,.82);color:var(--text);border:1px solid var(--border);border-radius:5px;padding:2px 8px;font-size:11px;font-weight:700;cursor:pointer;}
.cam-qbtn:active{opacity:.7;}
.alert-banner{position:absolute;top:10px;left:50%;transform:translateX(-50%);max-width:90%;background:rgba(239,68,68,.94);color:#fff;padding:6px 14px;border-radius:8px;font-size:13px;font-weight:800;text-align:center;display:none;z-index:60;box-shadow:0 4px 14px rgba(0,0,0,.5);}
#appRoot.cam-off .wrap{grid-template-columns:1fr;grid-template-rows:1fr auto;}
#appRoot.cam-off .right{order:1;grid-template-rows:48% 38% 14%;}
#appRoot.cam-off .left{order:2;flex-direction:row;align-items:stretch;}
#appRoot.cam-off .cam-box{display:none;}
#appRoot.cam-off .soft-thr{flex:1 1 42%;min-width:0;}
#appRoot.cam-off .ctrl-bar{flex:1 1 58%;min-width:0;}
#appRoot.cam-off .g-card svg{max-width:168px;}
#appRoot.cam-off .g-num{font-size:clamp(24px,4.0vw,40px);}
#appRoot.cam-off .g-unit{font-size:12px;}
#appRoot.cam-off .g-lbl{font-size:13px;}
#appRoot.cam-off .g-sub{font-size:12px;}
#appRoot.cam-off .big-num{font-size:clamp(28px,4.8vw,48px);}
#appRoot.cam-off .big-head,#appRoot.cam-off .big-sub{font-size:13px;}
.ctrl-bar{display:grid;grid-template-columns:repeat(5,1fr);gap:5px;}
.soft-thr{background:var(--panel);border:1px solid var(--border);border-radius:8px;padding:6px 10px;display:flex;align-items:center;gap:8px;touch-action:none;}
.soft-thr.on{border-color:var(--warn);background:#1f190c;}
.soft-thr-lbl{font-size:11px;font-weight:800;font-family:monospace;color:var(--accent);white-space:nowrap;min-width:108px;}
.soft-thr-track{position:relative;flex:1;height:26px;background:#0b0f14;border:1px solid var(--border);border-radius:13px;overflow:hidden;cursor:pointer;touch-action:none;}
.soft-thr-fill{position:absolute;left:0;top:0;bottom:0;width:0%;background:linear-gradient(90deg,#22c55e,#f59e0b);}
.soft-thr-thumb{position:absolute;top:2px;bottom:2px;width:20px;margin-left:-10px;left:0%;background:#e6edf5;border:2px solid var(--warn);border-radius:10px;box-shadow:0 0 6px rgba(0,0,0,.6);pointer-events:none;}
.btn{background:var(--panel);color:var(--text);border:1px solid var(--border);border-radius:8px;padding:8px 3px;font-size:11px;font-weight:700;cursor:pointer;text-align:center;touch-action:none;}
.btn:active{opacity:.7;}
.btn.active{border-color:var(--accent);color:var(--accent);background:#102536;}
.btn.cut-on{background:var(--err);border-color:#ff7b7b;color:#fff;}
.btn.test-on{background:var(--warn);border-color:#fde047;color:#0b0f14;}

.right{display:grid;grid-template-rows:46% 39% 15%;gap:6px;min-height:0;}
.gauges{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;}
.g-card{background:var(--panel);border:1px solid var(--border);border-radius:10px;display:flex;flex-direction:column;align-items:center;justify-content:center;position:relative;padding:4px;}
.g-card svg{width:100%;max-width:118px;height:auto;}
.g-bg{fill:none;stroke:#1e2a3a;stroke-width:10;}
.g-fg{fill:none;stroke:var(--accent);stroke-width:10;stroke-linecap:round;transform:rotate(-90deg);transform-origin:50% 50%;transition:stroke-dashoffset .18s linear,stroke .2s;}
.g-val{position:absolute;top:44%;transform:translateY(-50%);text-align:center;}
.g-num{font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:clamp(18px,2.7vw,28px);font-weight:800;line-height:1;}
.g-unit{font-size:10px;color:var(--muted);}
.g-lbl{font-size:11px;color:var(--muted);font-weight:700;margin-top:-4px;}
.g-sub{font-size:10px;font-family:monospace;color:var(--warn);}

.big-grid{display:grid;grid-template-columns:repeat(2,1fr);grid-template-rows:repeat(2,1fr);gap:6px;}
.big-card{background:var(--panel);border:1px solid var(--border);border-radius:10px;padding:6px 10px;display:flex;flex-direction:column;justify-content:space-between;}
.big-head{display:flex;justify-content:space-between;align-items:center;font-size:11px;color:var(--muted);font-weight:700;}
.big-num{font-family:ui-monospace,SFMono-Regular,Menlo,monospace;font-size:clamp(22px,3.6vw,36px);font-weight:900;color:var(--eva);letter-spacing:1px;line-height:1.05;}
.big-num span{font-size:13px;color:var(--muted);margin-left:4px;font-weight:600;}
.big-sub{font-size:11px;color:var(--text);font-family:monospace;opacity:.85;}
.thr-bar{height:6px;background:#0b0f14;border:1px solid var(--border);border-radius:4px;overflow:hidden;margin:2px 0;}
.thr-fill{height:100%;width:0%;background:var(--ok);transition:width .1s linear,background .15s;}

.status-bar{background:var(--panel);border:1px solid var(--border);border-radius:10px;padding:4px 8px;display:flex;align-items:center;justify-content:space-between;gap:6px;font-size:11px;font-family:monospace;}
.leds{display:flex;gap:8px;align-items:center;flex-wrap:wrap;}
.led{display:inline-flex;align-items:center;gap:4px;font-weight:700;white-space:nowrap;}
.wifi-list{display:flex;flex-wrap:wrap;gap:4px;margin-top:4px;max-height:92px;overflow-y:auto;}
.wifi-chip{background:#102536;color:var(--text);border:1px solid var(--border);border-radius:6px;padding:3px 7px;font-size:11px;font-family:monospace;cursor:pointer;}
.wifi-chip:active{border-color:var(--accent);}
.dot{width:9px;height:9px;border-radius:50%;background:#475569;display:inline-block;}
.dot.ok{background:var(--ok);box-shadow:0 0 6px var(--ok);}
.dot.warn{background:var(--warn);box-shadow:0 0 6px var(--warn);}
.dot.err{background:var(--err);box-shadow:0 0 6px var(--err);}
.modal{position:absolute;inset:0;background:rgba(0,0,0,.78);display:none;align-items:center;justify-content:center;z-index:99;padding:10px;}
.modal.open{display:flex;}
.m-box{background:var(--panel);border:1px solid var(--border);border-radius:12px;padding:12px 14px;width:100%;max-width:460px;max-height:92%;overflow-y:auto;}
.m-box h3{font-size:14px;margin-bottom:8px;color:var(--accent);}
.m-grid{display:grid;grid-template-columns:1fr 1fr;gap:6px;font-size:12px;}
.m-full{grid-column:1 / -1;}
.m-box label{display:flex;flex-direction:column;gap:2px;color:var(--muted);}
.m-box input,.m-box select{background:#0b0f14;border:1px solid var(--border);color:var(--text);padding:6px 8px;border-radius:6px;font-size:12px;}
.m-act{display:flex;gap:8px;justify-content:flex-end;margin-top:10px;}
</style>
</head>
<body>
<div id="appRoot">
<div id="alert" class="alert-banner"></div>
<div class="wrap">
  <div class="left">
    <div class="cam-box">
      <img id="cam" class="mirror" alt="REAR CAM 130°">
      <div id="camTag" class="cam-tag">REAR 130°</div>
      <button id="camQBtn" class="cam-qbtn" onclick="cycleCamQ()">Q: AUTO</button>
    </div>
    <div id="softThrBox" class="soft-thr">
      <span id="softThrLbl" class="soft-thr-lbl">SOFT 0% (0.0A)</span>
      <div id="softThrTrack" class="soft-thr-track">
        <div id="softThrFill" class="soft-thr-fill"></div>
        <div id="softThrThumb" class="soft-thr-thumb"></div>
      </div>
    </div>
    <div class="ctrl-bar">
      <button class="btn active" id="btnMode" onclick="cycleMode()">MODE: ECO</button>
      <button class="btn" id="btnCut" onclick="toggleCut()">CUT: OFF</button>
      <button class="btn" id="btnTest" oncontextmenu="return false">TEST 3A</button>
      <button class="btn" id="btnCam" onclick="toggleCam()">CAM: ON</button>
      <button class="btn" onclick="resetTrip()">TRIP RST</button>
    </div>
  </div>

  <div class="right">
    <div class="gauges">
      <div class="g-card">
        <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcSpd" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
        <div class="g-val"><div id="vSpd" class="g-num">0.0</div><div class="g-unit">km/h</div></div>
        <div class="g-lbl">SPEED</div>
        <div id="vGpsSpd" class="g-sub">GPS 0.0</div>
      </div>
      <div class="g-card">
        <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcPwr" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
        <div class="g-val"><div id="vPwr" class="g-num">0</div><div class="g-unit">W</div></div>
        <div class="g-lbl">POWER</div>
        <div id="vDPwr" class="g-sub">Δ0W/s</div>
      </div>
      <div class="g-card">
        <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcVbat" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
        <div class="g-val"><div id="vVbat" class="g-num">0.0</div><div class="g-unit">V</div></div>
        <div class="g-lbl">BATT V</div>
        <div id="vSoc" class="g-sub">100%</div>
      </div>
      <div class="g-card">
        <svg viewBox="0 0 120 120"><circle class="g-bg" cx="60" cy="60" r="48"/><circle id="arcIbat" class="g-fg" cx="60" cy="60" r="48" stroke-dasharray="301.6" stroke-dashoffset="301.6"/></svg>
        <div class="g-val"><div id="vIbat" class="g-num">0.0</div><div class="g-unit">A</div></div>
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
        <div class="big-sub">MOTOR V: <b id="vVmot">0.0</b> V</div>
      </div>
      <div class="big-card">
        <div class="big-head"><span>TRIP DISTANCE</span><span id="vElap">00:00</span></div>
        <div class="big-num"><b id="vDist">0.00</b><span>km</span></div>
        <div class="big-sub">TIME: <b id="vClock">--:--:--</b></div>
      </div>
      <div class="big-card">
        <div class="big-head"><span>ESC / THROTTLE</span><span id="vThr" style="color:var(--accent)">THR 0% (0.00V)</span></div>
        <div class="big-num"><b id="vTemp">0.0</b><span>℃</span></div>
        <div class="thr-bar"><div id="thrFill" class="thr-fill"></div></div>
        <div class="big-sub">IMU G: <b id="vImu">0.00</b> | FAULT: <b id="vFault">0</b></div>
      </div>
    </div>

    <div class="status-bar">
      <div class="leds">
        <span class="led"><i id="dWs" class="dot"></i>WS</span>
        <span id="ledNet" class="led" style="cursor:pointer;" onclick="openCfg()" title="Wi-Fi設定"><i id="dNet" class="dot"></i>NET:<b id="vNet">--</b></span>
        <span class="led"><i id="dVesc" class="dot"></i>VESC</span>
        <span class="led"><i id="dGps" class="dot"></i>GPS:<b id="vSat">0</b></span>
        <span class="led"><i id="dPit" class="dot"></i>PIT:<b id="vPit">IDLE</b></span>
      </div>
      <div style="display:flex;align-items:center;gap:5px;">
        <button id="btnRot" class="btn" style="padding:3px 6px;font-size:11px;" onclick="cycleRot()">↻AUTO</button>
        <button id="btnCloud" class="btn" style="padding:3px 7px;font-size:11px;" onclick="cycleCloud()">UP:AUTO</button>
        <div style="display:flex;flex-direction:column;align-items:flex-end;line-height:1.1;cursor:pointer;" onclick="openCfg()" title="Wi-Fi設定を開く">
          <span id="vSsid" style="font-size:10px;color:var(--accent);max-width:130px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">--</span>
          <span id="vIp" style="font-size:10px;color:var(--muted);">--</span>
        </div>
        <button class="btn" style="padding:3px 8px;font-size:12px;" onclick="openCfg()">⚙</button>
      </div>
    </div>
  </div>
</div>

<div id="cfgModal" class="modal">
  <div class="m-box">
    <h3>KV-40 システム設定 (無線NVS保存)</h3>
    <div id="cNetInfo" style="background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:6px 8px;margin-bottom:8px;font-size:11px;font-family:monospace;color:var(--muted);line-height:1.45;">接続情報取得中...</div>
    <div style="background:#0b0f14;border:1px solid var(--accent);border-radius:8px;padding:8px;margin-bottom:8px;">
      <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:6px;font-size:11px;font-weight:700;color:var(--accent);">
        <span>電源・出力プリセット (VESC+MCU即時切替)</span>
        <span id="cPreSt" style="font-family:monospace;color:var(--ok);">待機中</span>
      </div>
      <div id="cPreTabs" style="display:grid;grid-template-columns:repeat(4,1fr);gap:4px;margin-bottom:6px;">
        <button type="button" class="btn active" id="preBtn0" onclick="selectPreset(0)">P1</button>
        <button type="button" class="btn" id="preBtn1" onclick="selectPreset(1)">P2</button>
        <button type="button" class="btn" id="preBtn2" onclick="selectPreset(2)">P3</button>
        <button type="button" class="btn" id="preBtn3" onclick="selectPreset(3)">P4</button>
      </div>
      <div class="m-grid" style="margin-bottom:6px;">
        <label class="m-full">スロット名<input id="cPreName" maxlength="20"></label>
        <label>VESCモーター最大 [A]<input id="cVescMotA" type="number" min="5" max="55" step="1"></label>
        <label>VESC電池最大 [A]<input id="cVescBatA" type="number" min="2" max="45" step="1"></label>
        <label>VESCカット開始 [V]<input id="cCutStart" type="number" min="8.5" max="56" step="0.5"></label>
        <label>VESCカット終了 [V]<input id="cCutEnd" type="number" min="8.0" max="54" step="0.5"></label>
      </div>
      <div style="display:flex;gap:6px;">
        <button type="button" class="btn active" style="flex:1;padding:6px;" onclick="applyPreset(false)">この設定を即時適用</button>
        <button type="button" class="btn" style="flex:1;padding:6px;border-color:var(--warn);color:var(--warn);" onclick="applyPreset(true)">スロット上書き保存＆適用</button>
      </div>
    </div>
    <div class="m-grid">
      <label class="m-full">Wi-Fi SSID (親ルーター / テザリング 2.4GHz)<input id="cSsid" type="text" autocomplete="off" autocorrect="off" autocapitalize="off" spellcheck="false"></label>
      <label class="m-full">Wi-Fi パスワード<input id="cPass" type="text" autocomplete="off" autocorrect="off" autocapitalize="off" spellcheck="false"></label>
      <div class="m-full" style="background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:6px 8px;">
        <div style="display:flex;gap:6px;align-items:center;">
          <button id="btnWifiScan" type="button" class="btn" style="flex:1;padding:5px;" onclick="scanWifi()">周囲2.4GHzスキャン</button>
          <button id="btnWifiConn" type="button" class="btn active" style="flex:1;padding:5px;" onclick="connectWifiNow()">Wi-Fi保存＆即時接続</button>
        </div>
        <div id="cWifiSt" style="font-family:monospace;font-size:11px;color:var(--muted);margin-top:4px;">AP(KV40-HUD)は常時維持されます</div>
        <div id="cWifiList" class="wifi-list"></div>
      </div>
      <label class="m-full">Cloudflare Ingest URL<input id="cUrl"></label>
      <label>認証キー (X-KV40-Key)<input id="cKey"></label>
      <label>車両ID<input id="cVeh"></label>
      <label>タイヤ外周長 [m]<input id="cWheel" type="number" step="0.001"></label>
      <label>モーター極対数<input id="cPole" type="number" step="1"></label>
      <label>モーター回転方向 (VESC)<select id="cMotInv"><option value="1">反転 ON (現在の正方向)</option><option value="0">標準 OFF (逆回転)</option></select></label>
      <label>画面回転 (PWA表示)<select id="cHudRot"><option value="0">AUTO (縦持ち時→90°横化)</option><option value="1">0° (標準)</option><option value="2">90° (右回転)</option><option value="3">180° (上下反転)</option><option value="4">270° (左回転)</option></select></label>
      <div class="m-full" style="display:flex;align-items:center;justify-content:space-between;gap:8px;background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:6px 8px;">
        <span id="cHallSt" style="font-family:monospace;font-size:11px;color:var(--muted);">相線・ホール変更時: 配列を自動計測(約10秒)</span>
        <button id="btnHallDet" type="button" class="btn active" style="padding:5px 10px;white-space:nowrap;" onclick="runHallDetect()">HALL再同定</button>
      </div>
      <label>電池総容量 [Wh]<input id="cCap" type="number" step="0.5"></label>
      <label>動作モード<select id="cDemo"><option value="0">実機 (VESC+GPS)</option><option value="1">デモ (模擬5Hz)</option></select></label>
      <label>MCU低電圧制限 [V]<input id="cLowV" type="number" min="5" max="60" step="0.5"></label>
      <label>過電圧警告 [V]<input id="cHighV" type="number" min="20" max="62" step="0.5"></label>
      <label>ECO上限 [A]<input id="cEcoA" type="number" min="1" max="60" step="0.5"></label>
      <label>NORM上限 [A]<input id="cNormA" type="number" min="1" max="60" step="0.5"></label>
      <label>FULL上限 [A]<input id="cFullA" type="number" min="1" max="60" step="0.5"></label>
      <label>テスト駆動 [A] (最大8A)<input id="cTestA" type="number" min="0.5" max="8" step="0.5"></label>
      <label>スロットル不感帯 [%]<input id="cThrDb" type="number" min="0" max="30" step="1"></label>
      <label>クラウド送信 (起動時)<select id="cCloudMode"><option value="0">AUTO (走行/操作時のみ)</option><option value="1">ON (常時送信)</option><option value="2">OFF (完全停止)</option></select></label>
      <label>カメラ上下反転<select id="cVflip"><option value="1">反転 ON</option><option value="0">反転 OFF</option></select></label>
      <label>カメラ左右反転(ミラー)<select id="cHmirror"><option value="0">通常 (OFF)</option><option value="1">ミラー (ON)</option></select></label>
      <label>カメラ品質モード<select id="cCamMode"><option value="0">AUTO (動的適応)</option><option value="1">HIGH (高画質 Q65)</option><option value="2">LITE (軽量 Q28)</option><option value="3">MANUAL (手動)</option></select></label>
      <label>手動品質 Q (15-80)<input id="cCamQ" type="number" min="15" max="80" step="1"></label>
      <label>手動間隔 [ms] (20-120)<input id="cCamDelay" type="number" min="20" max="120" step="5"></label>
      <label class="m-full">スロットル制御権限<select id="cThr"><option value="0">Phase1: VESC直結 (監視のみ)</option><option value="1">Phase2: AtomS3R全権限 (GPIO7)</option></select></label>
      <div class="m-full" style="display:flex;flex-direction:column;gap:4px;background:#0b0f14;border:1px solid var(--border);border-radius:6px;padding:6px 8px;font-family:monospace;font-size:11px;">
        <div>VESC ADC1: <b id="cVescAdc" style="color:var(--ok)">0.00V (0%)</b> | ADC2: <b id="cVescAdc2" style="color:var(--warn)">0.00V</b></div>
        <div style="display:flex;align-items:center;justify-content:space-between;">
          <span>G7 ADC: <b id="cRawAdc" style="color:var(--accent)">0 (0.00V)</b></span>
          <span style="display:flex;gap:5px;">
            <button type="button" class="btn" style="padding:3px 7px;" onclick="setAdcMin()">最小セット</button>
            <button type="button" class="btn" style="padding:3px 7px;" onclick="setAdcMax()">最大セット</button>
          </span>
        </div>
      </div>
      <label>G7 ADC最小 (0%)<input id="cThrMin" type="number" min="0" max="4095" step="1"></label>
      <label>G7 ADC最大 (100%)<input id="cThrMax" type="number" min="0" max="4095" step="1"></label>
      <div class="m-full" style="display:flex;gap:6px;margin-top:2px;">
        <a class="btn active" style="flex:1;text-decoration:none;display:block;" href="/update">無線OTA更新 (/update)</a>
        <a class="btn" style="flex:1;text-decoration:none;display:block;" href="/logs" target="_blank">診断ログ (/logs)</a>
      </div>
    </div>
    <div class="m-act" style="justify-content:space-between;">
      <button class="btn" style="border-color:var(--err);color:#fca5a5;" onclick="resetCfg()">初期値戻し</button>
      <div style="display:flex;gap:6px;">
        <button class="btn" onclick="closeCfg()">キャンセル</button>
        <button class="btn active" onclick="saveCfg()">保存して再起動</button>
      </div>
    </div>
  </div>
</div>
</div>

<script>
const C = 301.6;
const MODES = ['ECO', 'NORM', 'FULL'];
const CAM_MODES = ['AUTO', 'HIGH', 'LITE', 'MAN'];
const CLOUD_MODES = ['AUTO', 'ON', 'OFF'];
const ROT_LABELS = ['AUTO', '0°', '90°', '180°', '270°'];
let ws = null, camOn = true, camFallback = false, camTimer = null, mode = 0, camMode = 0, cloudMode = 0, cut = false, startMs = Date.now(), lowVoltWarn = 42.0, highVoltWarn = 56.5, testAmps = 3.0, lastRawAdc = 0, testTimer = null, softThrVal = 0, softThrTimer = null;
let rotMode = 0, rotLocalOverridden = false, activeDeg = 0;
let presetsData = [
  {name:'40S1P 標準', vescMotA:30, vescBatA:15, cutStartV:40, cutEndV:36, lowVoltWarn:42, ecoA:10, normA:18, fullA:28},
  {name:'40S1P 登坂粘り', vescMotA:42, vescBatA:18, cutStartV:33, cutEndV:29, lowVoltWarn:32, ecoA:12, normA:24, fullA:40},
  {name:'20S2P (24V系)', vescMotA:42, vescBatA:30, cutStartV:18, cutEndV:15, lowVoltWarn:17.5, ecoA:12, normA:24, fullA:40},
  {name:'下限解放テスト', vescMotA:45, vescBatA:30, cutStartV:8.5, cutEndV:8, lowVoltWarn:7.5, ecoA:15, normA:30, fullA:45}
];
let selPreset = 0;
function renderPresetTabs(){
  for(let i = 0; i < 4; i++){
    const b = document.getElementById('preBtn' + i);
    if(!b) continue;
    const nm = (presetsData[i] && presetsData[i].name) ? presetsData[i].name : ('P' + (i + 1));
    b.textContent = (i + 1) + ':' + nm.slice(0, 7);
    b.className = (i === selPreset) ? 'btn active' : 'btn';
  }
}
function selectPreset(idx){
  selPreset = Math.max(0, Math.min(3, idx));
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
    slot: selPreset,
    saveSlot: !!saveSlot,
    name: document.getElementById('cPreName').value || ('P' + (selPreset + 1)),
    vescMotA: parseFloat(document.getElementById('cVescMotA').value) || 30,
    vescBatA: parseFloat(document.getElementById('cVescBatA').value) || 15,
    cutStartV: parseFloat(document.getElementById('cCutStart').value) || 40,
    cutEndV: parseFloat(document.getElementById('cCutEnd').value) || 36,
    lowVoltWarn: parseFloat(document.getElementById('cLowV').value) || 42,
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
try {
  const savedRot = localStorage.getItem('kv40_rot');
  if(savedRot !== null){
    rotMode = Math.max(0, Math.min(4, parseInt(savedRot, 10) || 0));
    rotLocalOverridden = true;
  }
} catch(e){}
const camEl = document.getElementById('cam');

function applyRotation(){
  const root = document.getElementById('appRoot');
  if(!root) return;
  const W = window.innerWidth || document.documentElement.clientWidth || 800;
  const H = window.innerHeight || document.documentElement.clientHeight || 480;
  let deg = 0;
  if(rotMode === 0) deg = (H > W) ? 90 : 0;
  else if(rotMode === 1) deg = 0;
  else if(rotMode === 2) deg = 90;
  else if(rotMode === 3) deg = 180;
  else if(rotMode === 4) deg = 270;
  activeDeg = deg;
  const swap = (deg === 90 || deg === 270);
  root.style.width  = (swap ? H : W) + 'px';
  root.style.height = (swap ? W : H) + 'px';
  root.style.transform = deg === 0 ? 'translate(-50%,-50%)' : ('translate(-50%,-50%) rotate(' + deg + 'deg)');
  const b = document.getElementById('btnRot');
  if(b) b.textContent = '↻' + (ROT_LABELS[rotMode] || 'AUTO');
}
function cycleRot(){
  rotMode = (rotMode + 1) % 5;
  rotLocalOverridden = true;
  try { localStorage.setItem('kv40_rot', String(rotMode)); } catch(e){}
  applyRotation();
}
window.addEventListener('resize', applyRotation);
window.addEventListener('orientationchange', () => setTimeout(applyRotation, 120));
applyRotation();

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
  softThrVal = active ? Math.max(0, Math.min(100, Math.round(pct))) : 0;
  if(fill) fill.style.width = softThrVal + '%';
  if(thumb) thumb.style.left = softThrVal + '%';
  if(box) box.className = (softThrVal > 0) ? 'soft-thr on' : 'soft-thr';
  if(lbl && !active) lbl.textContent = 'SOFT 0% (0.0A)';
  if(softThrVal > 0 && !cut){
    sendCmd({cmd:'soft_thr', val: softThrVal / 100.0});
    if(!softThrTimer){
      softThrTimer = setInterval(() => {
        if(softThrVal > 0 && !cut) sendCmd({cmd:'soft_thr', val: softThrVal / 100.0});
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
  const calcPct = (cx, cy) => {
    const r = trk.getBoundingClientRect();
    let ratio = 0;
    if(activeDeg === 90)       ratio = (cy - r.top) / Math.max(1, r.height);
    else if(activeDeg === 270) ratio = (r.bottom - cy) / Math.max(1, r.height);
    else if(activeDeg === 180) ratio = (r.right - cx) / Math.max(1, r.width);
    else                       ratio = (cx - r.left) / Math.max(1, r.width);
    return Math.max(0, Math.min(100, Math.round(ratio * 100)));
  };
  const onStop = (ev) => {
    if(ev && ev.cancelable) ev.preventDefault();
    dragging = false;
    updateSoftThr(0, false);
  };
  trk.addEventListener('pointerdown', (ev) => {
    if(ev.cancelable) ev.preventDefault();
    dragging = true;
    try { trk.setPointerCapture(ev.pointerId); } catch(e){}
    updateSoftThr(calcPct(ev.clientX, ev.clientY), true);
  });
  trk.addEventListener('pointermove', (ev) => {
    if(!dragging) return;
    if(ev.cancelable) ev.preventDefault();
    updateSoftThr(calcPct(ev.clientX, ev.clientY), true);
  });
  trk.addEventListener('pointerup', onStop);
  trk.addEventListener('pointercancel', onStop);
  trk.addEventListener('lostpointercapture', onStop);
  window.addEventListener('blur', onStop);
})();
function setAdcMin(){ document.getElementById('cThrMin').value = lastRawAdc; }
function setAdcMax(){ document.getElementById('cThrMax').value = lastRawAdc; }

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
function setDot(id, cls){
  document.getElementById(id).className = 'dot ' + cls;
}
function sendCmd(obj){
  if(ws && ws.readyState === 1) ws.send(JSON.stringify(obj));
}
function cycleMode(){
  mode = (mode + 1) % 3;
  sendCmd({cmd:'mode', val:mode});
}
function cycleCamQ(){
  camMode = (camMode + 1) % 3; // AUTO -> HIGH -> LITE
  document.getElementById('camQBtn').textContent = 'Q: ' + CAM_MODES[camMode];
  sendCmd({cmd:'cam_mode', val:camMode});
}
function cycleCloud(){
  cloudMode = (cloudMode + 1) % 3; // AUTO -> ON -> OFF
  updateCloudBtn(cloudMode, 0);
  sendCmd({cmd:'cloud_mode', val:cloudMode});
}
function updateCloudBtn(cm, active){
  const btn = document.getElementById('btnCloud');
  if(!btn) return;
  btn.textContent = 'UP:' + (CLOUD_MODES[cm] || 'AUTO');
  btn.className = (cm === 1 || (cm === 0 && active)) ? 'btn active' : 'btn';
  btn.style.opacity = (cm === 2) ? '0.55' : '1';
}
function toggleCut(){
  cut = !cut;
  sendCmd({cmd:'cut', val:cut ? 1 : 0});
}
function resetTrip(){
  startMs = Date.now();
  sendCmd({cmd:'reset_trip'});
}
async function openCfg(){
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
    document.getElementById('cHudRot').value = String(rotLocalOverridden ? rotMode : (c.hudRot ?? 0));
    document.getElementById('cCap').value   = c.cap || 96;
    document.getElementById('cDemo').value     = c.demo ? '1' : '0';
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
    document.getElementById('cCamQ').value     = c.camQ ?? 50;
    document.getElementById('cCamDelay').value = c.camDelay ?? 55;
    document.getElementById('cThr').value      = c.thrMode ? '1' : '0';
    document.getElementById('cThrMin').value   = c.thrMin ?? 950;
    document.getElementById('cThrMax').value   = c.thrMax ?? 3400;
    if(Array.isArray(c.presets) && c.presets.length === 4) presetsData = c.presets;
    selPreset = Math.max(0, Math.min(3, c.activePreset ?? 0));
    renderPresetTabs();
    const ap = presetsData[selPreset] || presetsData[0];
    document.getElementById('cPreName').value  = ap.name || '';
    document.getElementById('cVescMotA').value = c.vescMotA ?? ap.vescMotA;
    document.getElementById('cVescBatA').value = c.vescBatA ?? ap.vescBatA;
    document.getElementById('cCutStart').value = c.vescCutStart ?? ap.cutStartV;
    document.getElementById('cCutEnd').value   = c.vescCutEnd ?? ap.cutEndV;
    const preSt = document.getElementById('cPreSt');
    if(preSt){ preSt.style.color = 'var(--ok)'; preSt.textContent = 'VESC実測値表示中'; }
    const netEl = document.getElementById('cNetInfo');
    if(netEl){
      const staLine = c.staConnected
        ? ('STA: ' + (c.staSsid || '--') + ' (' + (c.staIp || '--') + ' ' + (c.staRssi ?? 0) + 'dBm)')
        : 'STA: 未接続';
      const apLine = 'AP: ' + (c.apSsid || 'KV40-HUD') + ' (' + (c.apIp || '192.168.4.1') + ' / ' + (c.apClients ?? 0) + '台)';
      const heapLine = (c.freeHeap !== undefined) ? (' | HEAP:' + Math.round(c.freeHeap/1024) + 'KB(min ' + Math.round((c.minFreeHeap||0)/1024) + 'KB)') : '';
      netEl.textContent = staLine + ' | ' + apLine + heapLine
        + ' | VESC: ' + (c.vescMotA ?? '--') + 'A/' + (c.vescBatA ?? '--') + 'A Cut ' + (c.vescCutStart ?? '--') + '-' + (c.vescCutEnd ?? '--') + 'V | DIR:' + (c.motorInvert === false ? 'STD(0)' : 'INV(1)');
    }
    loadCachedWifi();
  }catch(e){}
  document.getElementById('cfgModal').classList.add('open');
}
function closeCfg(){ document.getElementById('cfgModal').classList.remove('open'); }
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
      if(st){ st.style.color = 'var(--accent)'; st.textContent = '選択: ' + n.ssid + ' (パスワード確認後に即時接続)'; }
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
      if(st){ st.style.color = 'var(--muted)'; st.textContent = '検出済 ' + j.nets.length + '件 (タップでSSID入力 / 再スキャン可)'; }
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
    if(st){ st.style.color = 'var(--warn)'; st.textContent = 'スキャン一時断: もう一度押すと結果を取得できます'; }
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
  if(st){ st.style.color = 'var(--warn)'; st.textContent = ssid + ' へ保存＆切替要求中...'; }
  try{
    const r = await fetch('/api/wifi/connect', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({ssid, pass})});
    const j = await r.json();
    if(!j.ok){
      if(st){ st.style.color = 'var(--err)'; st.textContent = 'エラー: ' + (j.msg || 'ERR'); }
      if(btn) btn.disabled = false;
      return;
    }
    if(st){ st.style.color = 'var(--warn)'; st.textContent = 'NVS保存済。' + ssid + ' への接続結果を確認中...'; }
    let connected = false;
    for(let i = 0; i < 8; i++){
      await new Promise(res => setTimeout(res, 1200));
      try{
        const cr = await fetch('/api/config');
        const c = await cr.json();
        if(c.staConnected && c.staSsid === ssid){
          connected = true;
          if(st){ st.style.color = 'var(--ok)'; st.textContent = 'STA接続成功: ' + c.staSsid + ' (' + c.staIp + ' ' + c.staRssi + 'dBm)'; }
          const netEl = document.getElementById('cNetInfo');
          if(netEl) netEl.textContent = 'STA: ' + c.staSsid + ' (' + c.staIp + ' ' + c.staRssi + 'dBm) | AP: ' + (c.apSsid || 'KV40-HUD') + ' (' + (c.apIp || '192.168.4.1') + ')';
          break;
        }
      }catch(e){}
    }
    if(!connected && st){
      st.style.color = 'var(--warn)';
      st.textContent = '切替実行済(応答待ちタイムアウト): 下部NETランプとSSID表示を確認してください';
    }
  }catch(e){
    if(st){ st.style.color = 'var(--err)'; st.textContent = '送信エラー: 接続状態を確認して再試行してください'; }
  }
  if(btn) btn.disabled = false;
}
async function runHallDetect(){
  if(!confirm('車輪が数秒間ゆっくり動きます。後輪が浮いて安全であることを確認し、ホールセンサー再同定を実行しますか？')) return;
  const btn = document.getElementById('btnHallDet');
  const st  = document.getElementById('cHallSt');
  if(btn) btn.disabled = true;
  if(st){ st.style.color = 'var(--warn)'; st.textContent = '計測中(約10秒)...車輪に触れないでください'; }
  try{
    const r = await fetch('/api/vesc/detect_hall', {method:'POST'});
    const j = await r.json();
    if(j.ok){
      if(st){ st.style.color = 'var(--ok)'; st.textContent = '保存完了: [' + (j.hall || []).join(',') + ']'; }
    } else {
      if(st){ st.style.color = 'var(--err)'; st.textContent = '失敗: ' + (j.msg || ('err=' + j.err)); }
    }
  }catch(e){
    if(st){ st.style.color = 'var(--err)'; st.textContent = '通信エラー: ' + e; }
  }
  if(btn) btn.disabled = false;
}
async function resetCfg(){
  if(!confirm('NVS設定を初期値へ戻して再起動しますか？')) return;
  await fetch('/api/config/reset', {method:'POST'});
  alert('初期化しました。再起動します...');
  closeCfg();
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
    hudRot: parseInt(document.getElementById('cHudRot').value, 10) || 0,
    cap:   parseFloat(document.getElementById('cCap').value) || 96,
    demo:  document.getElementById('cDemo').value === '1',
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
    camQ:       parseInt(document.getElementById('cCamQ').value, 10) || 50,
    camDelay:   parseInt(document.getElementById('cCamDelay').value, 10) || 55,
    thrMode: document.getElementById('cThr').value === '1',
    thrMin:  parseInt(document.getElementById('cThrMin').value, 10) || 0,
    thrMax:  parseInt(document.getElementById('cThrMax').value, 10) || 4095
  };
  rotMode = body.hudRot;
  rotLocalOverridden = true;
  try { localStorage.setItem('kv40_rot', String(rotMode)); } catch(e){}
  applyRotation();
  await fetch('/api/config', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
  alert('設定を保存しました。再起動します...');
  closeCfg();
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
    if(d.tamp !== undefined && !testTimer){
      testAmps = d.tamp;
      const bt = document.getElementById('btnTest');
      if(bt) bt.textContent = 'TEST ' + testAmps.toFixed(1) + 'A';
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

    document.getElementById('vDist').textContent = d.dist.toFixed(2);
    document.getElementById('vTemp').textContent = d.tf.toFixed(1);
    const thrPct = Math.round((d.thr || 0) * 100);
    const thrV = (d.thrv !== undefined) ? d.thrv : 0;
    document.getElementById('vThr').textContent = 'THR ' + thrPct + '% (' + thrV.toFixed(2) + 'V)';
    const tfEl = document.getElementById('thrFill');
    if(tfEl){
      tfEl.style.width = Math.max(0, Math.min(100, thrPct)) + '%';
      tfEl.style.background = thrPct > 85 ? '#ef4444' : (thrPct > 50 ? '#f59e0b' : '#22c55e');
    }
    const elVadc = document.getElementById('cVescAdc');
    if(elVadc && d.vadv !== undefined){
      elVadc.textContent = d.vadv.toFixed(2) + 'V (' + Math.round((d.vadl || 0) * 100) + '%)';
    }
    const elVadc2 = document.getElementById('cVescAdc2');
    if(elVadc2 && d.vad2v !== undefined){
      elVadc2.textContent = d.vad2v.toFixed(2) + 'V';
    }
    const elSoftLbl = document.getElementById('softThrLbl');
    if(elSoftLbl){
      elSoftLbl.textContent = 'SOFT ' + softThrVal + '% (' + (d.cmda || 0).toFixed(1) + 'A)';
    }
    if(d.adc !== undefined){
      lastRawAdc = d.adc;
      const elAdc = document.getElementById('cRawAdc');
      if(elAdc) elAdc.textContent = d.adc + ' (' + (d.madv || 0).toFixed(2) + 'V)';
    }
    document.getElementById('vImu').textContent = d.ax.toFixed(2);
    document.getElementById('vFault').textContent = d.flt;

    mode = d.mode || 0;
    cut = !!d.cut;
    document.getElementById('btnMode').textContent = 'MODE: ' + MODES[mode];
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
        if(ledNet) ledNet.title = 'STA: ' + (d.wssid || '--') + ' (' + (d.wip || '--') + ' ' + (d.wrssi || 0) + 'dBm) | AP接続:' + (d.apn || 0);
      } else if(d.wst === 1){
        setDot('dNet', 'warn');
        if(netEl) netEl.textContent = 'AP';
        if(ledNet) ledNet.title = 'APのみ稼働 (192.168.4.1 / ' + (d.apn || 0) + '台) - タップでWi-Fi設定';
      } else {
        setDot('dNet', 'err');
        if(netEl) netEl.textContent = 'OFF';
        if(ledNet) ledNet.title = 'ネットワーク未接続';
      }
    }
    setDot('dGps', d.gfix ? 'ok' : 'warn');
    document.getElementById('vSat').textContent = d.sat;
    if(d.upm !== undefined){
      cloudMode = d.upm;
      updateCloudBtn(cloudMode, d.upa);
    }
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
    if(d.vb > highVoltWarn) msg = 'OVER VOLTAGE WARNING: ' + d.vb.toFixed(1) + 'V (MAX 60V!)';
    else if(d.brg) msg = 'VESC TOOL TCP BRIDGE ACTIVE (:65102)';
    else if(d.vok && d.vb < lowVoltWarn) msg = 'LOW BATTERY: ' + d.vb.toFixed(1) + 'V';
    else if(d.tf > 70.0) msg = 'ESC OVER TEMP: ' + d.tf.toFixed(1) + '℃';
    else if(d.flt > 0) msg = 'VESC FAULT CODE: ' + d.flt;
    al.style.display = msg ? 'block' : 'none';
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
