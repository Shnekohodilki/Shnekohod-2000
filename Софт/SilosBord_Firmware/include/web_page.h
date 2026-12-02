#pragma once

#include <pgmspace.h>

const char WEB_PAGE_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="ru">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no, viewport-fit=cover">
<title>СилосБорд — Пульт</title>
<style>
  :root {
    --bg: #0d1117;
    --panel: #161b22;
    --border: #2a323d;
    --text: #e6edf3;
    --muted: #8b949e;
    --accent: #2f81f7;
    --ok: #2ea043;
    --warn: #d29922;
    --danger: #da3633;
  }
  * {
    box-sizing: border-box;
    -webkit-tap-highlight-color: transparent;
  }
  html, body {
    margin: 0;
    padding: 0;
    width: 100%;
    height: 100%;
    overflow: hidden;
    overscroll-behavior: none;
    touch-action: none;
    user-select: none;
    -webkit-user-select: none;
    -webkit-touch-callout: none;
    background: var(--bg);
    color: var(--text);
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
  }
  .app {
    display: flex;
    flex-direction: column;
    height: 100dvh;
    max-width: 560px;
    margin: 0 auto;
    padding: 8px 10px calc(10px + env(safe-area-inset-bottom));
    gap: 8px;
  }
  .header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 7px 10px;
    flex-shrink: 0;
  }
  .brand {
    display: flex;
    align-items: center;
    gap: 8px;
    font-weight: 700;
    font-size: 15px;
    letter-spacing: 0.4px;
  }
  .ws-pill {
    display: flex;
    align-items: center;
    gap: 6px;
    font-size: 12px;
    color: var(--muted);
  }
  .dot {
    width: 9px;
    height: 9px;
    border-radius: 50%;
    background: var(--danger);
    box-shadow: 0 0 6px var(--danger);
  }
  .dot.online {
    background: var(--ok);
    box-shadow: 0 0 8px var(--ok);
  }
  .icon-btn {
    background: #21262d;
    color: var(--text);
    border: 1px solid var(--border);
    border-radius: 8px;
    padding: 5px 10px;
    font-size: 13px;
    font-weight: 600;
    cursor: pointer;
  }
  .settings-bar {
    display: none;
    align-items: center;
    flex-wrap: wrap;
    gap: 6px;
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 8px 10px;
    flex-shrink: 0;
  }
  .settings-bar.open {
    display: flex;
  }
  .settings-bar label {
    font-size: 12px;
    color: var(--muted);
    white-space: nowrap;
  }
  .settings-bar input {
    flex: 1;
    min-width: 110px;
    background: var(--bg);
    color: var(--text);
    border: 1px solid var(--border);
    border-radius: 6px;
    padding: 6px 8px;
    font-size: 14px;
    touch-action: auto;
    user-select: text;
    -webkit-user-select: text;
  }
  .cam-wrap {
    position: relative;
    width: 100%;
    aspect-ratio: 4 / 3;
    max-height: 30dvh;
    background: #05070a;
    border: 1px solid var(--border);
    border-radius: 12px;
    overflow: hidden;
    flex-shrink: 0;
    display: flex;
    align-items: center;
    justify-content: center;
  }
  .cam-wrap img {
    width: 100%;
    height: 100%;
    object-fit: contain;
    display: block;
    pointer-events: none;
  }
  .cam-badge {
    position: absolute;
    top: 8px;
    left: 8px;
    background: rgba(13, 17, 23, 0.78);
    border: 1px solid var(--border);
    border-radius: 6px;
    padding: 3px 7px;
    font-size: 11px;
    font-weight: 600;
    color: var(--text);
    font-variant-numeric: tabular-nums;
    pointer-events: none;
  }
  .cam-fallback {
    position: absolute;
    inset: 0;
    display: none;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    gap: 6px;
    background: rgba(5, 7, 10, 0.86);
    color: var(--muted);
    font-size: 13px;
    text-align: center;
    padding: 10px;
  }
  .cam-fallback.visible {
    display: flex;
  }
  .telem {
    display: grid;
    grid-template-columns: 1fr 1fr 1.4fr;
    gap: 6px;
    flex-shrink: 0;
  }
  .card {
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 6px 8px;
    text-align: center;
  }
  .card .lbl {
    font-size: 10px;
    text-transform: uppercase;
    color: var(--muted);
    letter-spacing: 0.5px;
  }
  .card .val {
    font-size: 15px;
    font-weight: 700;
    margin-top: 2px;
    font-variant-numeric: tabular-nums;
  }
  .val.warn { color: var(--warn); }
  .val.danger { color: #ff6b6b; }
  .val.ok { color: #3fb950; }
  .controls {
    display: grid;
    grid-template-columns: 1.25fr 1fr 1fr;
    gap: 6px;
    flex-shrink: 0;
  }
  .btn {
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 11px 6px;
    font-size: 13px;
    font-weight: 700;
    color: var(--text);
    background: #21262d;
    cursor: pointer;
    transition: transform 0.06s ease, background 0.15s ease;
    text-align: center;
  }
  .btn:active {
    transform: scale(0.97);
  }
  .btn-estop {
    background: #5a1616;
    border-color: #9e2a2b;
    color: #ffd6d6;
  }
  .btn-estop.active {
    background: var(--danger);
    border-color: #ff7b72;
    color: #fff;
    box-shadow: 0 0 14px rgba(218, 54, 51, 0.65);
  }
  .btn-led.active {
    background: #6e4e0d;
    border-color: var(--warn);
    color: #ffe39b;
    box-shadow: 0 0 10px rgba(210, 153, 34, 0.35);
  }
  .btn-auto.active {
    background: #144620;
    border-color: var(--ok);
    color: #aff5b4;
  }
  .joy-zone {
    flex: 1;
    min-height: 165px;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: 14px;
    position: relative;
    padding: 6px;
  }
  #joyCanvas {
    display: block;
    touch-action: none;
  }
  .joy-meta {
    position: absolute;
    bottom: 6px;
    left: 12px;
    right: 12px;
    display: flex;
    justify-content: space-between;
    font-size: 11px;
    color: var(--muted);
    font-variant-numeric: tabular-nums;
    pointer-events: none;
  }
</style>
</head>
<body>
<div class="app">
  <div class="header">
    <div class="brand">
      <span id="wsDot" class="dot"></span>
      <span>СИЛОСБОРД</span>
    </div>
    <div style="display:flex;align-items:center;gap:8px;">
      <span id="wsText" class="ws-pill">Подключение...</span>
      <button id="btnSettings" class="icon-btn" type="button">⚙ Видео</button>
    </div>
  </div>

  <div id="settingsBar" class="settings-bar">
    <button id="btnModeEspNow" class="icon-btn" type="button">ESP-NOW</button>
    <label for="camIpInput">HTTP IP:</label>
    <input id="camIpInput" type="text" inputmode="decimal" value="192.168.4.2" placeholder="192.168.4.2">
    <button id="btnApplyCam" class="icon-btn" type="button">HTTP</button>
  </div>

  <div class="cam-wrap">
    <img id="camStream" alt="Видеопоток ESP32-CAM">
    <div id="camBadge" class="cam-badge">ESP-NOW: ожидание...</div>
    <div id="camFallback" class="cam-fallback">
      <div id="camFallbackMsg">Ожидание видеопотока ESP-NOW от камеры...</div>
      <button id="btnRetryCam" class="icon-btn" type="button">Переподключить</button>
    </div>
  </div>

  <div class="telem">
    <div class="card">
      <div class="lbl">Roll (Крен)</div>
      <div id="valRoll" class="val">0.0°</div>
    </div>
    <div class="card">
      <div class="lbl">Pitch (Тангаж)</div>
      <div id="valPitch" class="val">0.0°</div>
    </div>
    <div class="card">
      <div class="lbl">Статус</div>
      <div id="valStatus" class="val">ОЖИДАНИЕ</div>
    </div>
  </div>

  <div class="controls">
    <button id="btnEstop" class="btn btn-estop" type="button">E-STOP</button>
    <button id="btnLed" class="btn btn-led" type="button">Фонарик</button>
    <button id="btnAuto" class="btn btn-auto active" type="button">Авто-защита</button>
  </div>

  <div id="joyZone" class="joy-zone">
    <canvas id="joyCanvas"></canvas>
    <div class="joy-meta">
      <span id="metaLR">L: 0% | R: 0%</span>
      <span id="metaImu">IMU: --</span>
    </div>
  </div>
</div>

<script>
(() => {
  // Block iOS Safari pinch/double-tap zoom
  document.addEventListener('gesturestart', (e) => e.preventDefault(), { passive: false });
  document.addEventListener('dblclick', (e) => e.preventDefault(), { passive: false });

  const wsDot = document.getElementById('wsDot');
  const wsText = document.getElementById('wsText');
  const valRoll = document.getElementById('valRoll');
  const valPitch = document.getElementById('valPitch');
  const valStatus = document.getElementById('valStatus');
  const metaLR = document.getElementById('metaLR');
  const metaImu = document.getElementById('metaImu');

  const btnEstop = document.getElementById('btnEstop');
  const btnLed = document.getElementById('btnLed');
  const btnAuto = document.getElementById('btnAuto');
  const btnSettings = document.getElementById('btnSettings');
  const settingsBar = document.getElementById('settingsBar');
  const btnModeEspNow = document.getElementById('btnModeEspNow');
  const camIpInput = document.getElementById('camIpInput');
  const btnApplyCam = document.getElementById('btnApplyCam');
  const camStream = document.getElementById('camStream');
  const camBadge = document.getElementById('camBadge');
  const camFallback = document.getElementById('camFallback');
  const camFallbackMsg = document.getElementById('camFallbackMsg');
  const btnRetryCam = document.getElementById('btnRetryCam');

  const joyZone = document.getElementById('joyZone');
  const canvas = document.getElementById('joyCanvas');
  const ctx = canvas.getContext('2d');

  let state = {
    estop: false,
    led: false,
    antistuck: true
  };

  // --- Video stream (ESP-NOW WebSocket /video default, or optional HTTP MJPEG) ---
  let videoMode = 'espnow'; // 'espnow' | 'http'
  let savedIp = '192.168.4.2';
  try {
    localStorage.setItem('silosbord_video_mode', 'espnow');
    savedIp = localStorage.getItem('silosbord_cam_ip') || '192.168.4.2';
  } catch (_) {}
  camIpInput.value = savedIp;

  let videoWs = null;
  let videoReconnectTimer = null;
  let activeObjectUrl = null;
  let browserRxFrames = 0;
  let browserFpsTimer = null;
  let lastFrameAt = 0;

  function revokeOldUrl() {
    if (activeObjectUrl) {
      URL.revokeObjectURL(activeObjectUrl);
      activeObjectUrl = null;
    }
  }

  function stopEspNowVideo() {
    clearTimeout(videoReconnectTimer);
    if (videoWs) {
      videoWs.onopen = null;
      videoWs.onclose = null;
      videoWs.onerror = null;
      videoWs.onmessage = null;
      try { videoWs.close(); } catch (_) {}
      videoWs = null;
    }
    revokeOldUrl();
  }

  function startEspNowVideo() {
    stopEspNowVideo();
    videoMode = 'espnow';
    try { localStorage.setItem('silosbord_video_mode', 'espnow'); } catch (_) {}
    camFallbackMsg.textContent = 'Ожидание видеопотока ESP-NOW от камеры...';
    camFallback.classList.add('visible');
    camBadge.textContent = 'ESP-NOW: подключение...';

    const proto = location.protocol === 'https:' ? 'wss://' : 'ws://';
    const host = location.host || '192.168.4.1';
    videoWs = new WebSocket(proto + host + '/video');
    videoWs.binaryType = 'blob';

    function requestNextFrame() {
      if (videoMode === 'espnow' && videoWs && videoWs.readyState === WebSocket.OPEN) {
        videoWs.send('n');
      }
    }

    videoWs.onopen = () => {
      camBadge.textContent = 'ESP-NOW: ожидание кадров';
      requestNextFrame();
    };

    videoWs.onclose = () => {
      if (videoMode !== 'espnow') return;
      camBadge.textContent = 'ESP-NOW: переподкл...';
      camFallback.classList.add('visible');
      clearTimeout(videoReconnectTimer);
      videoReconnectTimer = setTimeout(startEspNowVideo, 1500);
    };

    videoWs.onerror = () => {
      if (videoWs) videoWs.close();
    };

    videoWs.onmessage = (ev) => {
      if (!(ev.data instanceof Blob) || ev.data.size === 0) return;
      const newUrl = URL.createObjectURL(ev.data);
      const oldUrl = activeObjectUrl;
      activeObjectUrl = newUrl;
      camStream.src = newUrl;
      if (oldUrl) {
        URL.revokeObjectURL(oldUrl);
      }
      camFallback.classList.remove('visible');
      browserRxFrames++;
      lastFrameAt = Date.now();
    };
  }

  function applyHttpCamera(ip) {
    stopEspNowVideo();
    videoMode = 'http';
    const clean = (ip || '192.168.4.2').trim().replace(/^https?:\/\//i, '').replace(/\/.*$/, '');
    if (!clean) return;
    camIpInput.value = clean;
    try {
      localStorage.setItem('silosbord_video_mode', 'http');
      localStorage.setItem('silosbord_cam_ip', clean);
    } catch (_) {}
    camFallbackMsg.textContent = 'HTTP поток недоступен (' + clean + ')';
    camFallback.classList.remove('visible');
    camBadge.textContent = 'HTTP: ' + clean;
    camStream.src = 'http://' + clean + '/stream?t=' + Date.now();
  }

  camStream.addEventListener('error', () => {
    if (videoMode === 'http') {
      camFallback.classList.add('visible');
    } else if (videoMode === 'espnow' && videoWs && videoWs.readyState === WebSocket.OPEN) {
      setTimeout(() => videoWs.send('n'), 80);
    }
  });
  camStream.addEventListener('load', () => {
    camFallback.classList.remove('visible');
    if (videoMode === 'espnow' && videoWs && videoWs.readyState === WebSocket.OPEN) {
      videoWs.send('n');
    }
  });

  btnSettings.addEventListener('click', () => {
    settingsBar.classList.toggle('open');
  });
  btnModeEspNow.addEventListener('click', () => {
    startEspNowVideo();
    settingsBar.classList.remove('open');
  });
  btnApplyCam.addEventListener('click', () => {
    applyHttpCamera(camIpInput.value);
    settingsBar.classList.remove('open');
  });
  btnRetryCam.addEventListener('click', () => {
    if (videoMode === 'espnow') startEspNowVideo();
    else applyHttpCamera(camIpInput.value);
  });

  browserFpsTimer = setInterval(() => {
    if (videoMode !== 'espnow') return;
    const fps = browserRxFrames;
    browserRxFrames = 0;
    if (Date.now() - lastFrameAt > 1200 && videoWs && videoWs.readyState === WebSocket.OPEN) {
      videoWs.send('n');
    }
    if (Date.now() - lastFrameAt > 2500 && lastFrameAt > 0) {
      camBadge.textContent = 'ESP-NOW: нет сигнала';
      camFallback.classList.add('visible');
    } else if (fps > 0) {
      camBadge.textContent = 'ESP-NOW: ' + fps + ' FPS';
    }
  }, 1000);

  if (videoMode === 'http') applyHttpCamera(savedIp);
  else startEspNowVideo();

  // --- Control WebSocket (/ws) ---
  let ws = null;
  let reconnectTimer = null;

  function setWsUi(online) {
    wsDot.classList.toggle('online', online);
    wsText.textContent = online ? 'Онлайн' : 'Переподкл...';
  }

  function sendJson(obj) {
    if (ws && ws.readyState === WebSocket.OPEN) {
      ws.send(JSON.stringify(obj));
    }
  }

  function connectWs() {
    const proto = location.protocol === 'https:' ? 'wss://' : 'ws://';
    const host = location.host || '192.168.4.1';
    ws = new WebSocket(proto + host + '/ws');

    ws.onopen = () => {
      setWsUi(true);
    };

    ws.onclose = () => {
      setWsUi(false);
      clearTimeout(reconnectTimer);
      reconnectTimer = setTimeout(connectWs, 1200);
    };

    ws.onerror = () => {
      ws.close();
    };

    ws.onmessage = (ev) => {
      try {
        const d = JSON.parse(ev.data);
        if (d.type !== 'telemetry') return;

        const roll = Number(d.roll || 0);
        const pitch = Number(d.pitch || 0);
        valRoll.textContent = roll.toFixed(1) + '°';
        valPitch.textContent = pitch.toFixed(1) + '°';

        valRoll.className = 'val' + (Math.abs(roll) > 35 ? ' danger' : (Math.abs(roll) > 25 ? ' warn' : ''));
        valStatus.textContent = d.status || 'IDLE';
        valStatus.className = 'val' + (d.estop ? ' danger' : (d.failsafe ? ' warn' : ' ok'));

        state.estop = Boolean(d.estop);
        state.led = Boolean(d.led);
        state.antistuck = Boolean(d.antistuck);
        syncButtons();

        metaImu.textContent = d.imu ? 'IMU: OK' : 'IMU: НЕТ';
        const lPct = Math.round(Number(d.left || 0) * 100);
        const rPct = Math.round(Number(d.right || 0) * 100);
        metaLR.textContent = `L: ${lPct}% | R: ${rPct}%`;
      } catch (_) {}
    };
  }
  connectWs();

  function syncButtons() {
    btnEstop.classList.toggle('active', state.estop);
    btnEstop.textContent = state.estop ? 'СБРОС E-STOP' : 'E-STOP';
    btnLed.classList.toggle('active', state.led);
    btnLed.textContent = state.led ? 'Фонарик: ВКЛ' : 'Фонарик';
    btnAuto.classList.toggle('active', state.antistuck);
    btnAuto.textContent = state.antistuck ? 'Авто-защита: ВКЛ' : 'Авто-защита: ВЫКЛ';
  }

  btnEstop.addEventListener('click', () => {
    state.estop = !state.estop;
    syncButtons();
    sendJson({ type: 'estop', state: state.estop });
  });

  btnLed.addEventListener('click', () => {
    state.led = !state.led;
    syncButtons();
    sendJson({ type: 'led', state: state.led });
  });

  btnAuto.addEventListener('click', () => {
    state.antistuck = !state.antistuck;
    syncButtons();
    sendJson({ type: 'antistuck', enabled: state.antistuck });
  });

  // --- Virtual Canvas Joystick ---
  let size = 220;
  let cx = 110;
  let cy = 110;
  let maxR = 80;
  let knobR = 28;
  let joyX = 0; // -1..1
  let joyY = 0; // -1..1 (up is +1)
  let activePointerId = null;
  let lastSentMs = 0;
  let holdTimer = null;

  function resizeCanvas() {
    const rect = joyZone.getBoundingClientRect();
    const avail = Math.min(rect.width - 16, rect.height - 28);
    size = Math.max(150, Math.min(300, Math.floor(avail)));
    const dpr = window.devicePixelRatio || 1;
    canvas.style.width = size + 'px';
    canvas.style.height = size + 'px';
    canvas.width = Math.floor(size * dpr);
    canvas.height = Math.floor(size * dpr);
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    cx = size / 2;
    cy = size / 2;
    knobR = Math.max(22, Math.round(size * 0.13));
    maxR = Math.max(40, size / 2 - knobR - 10);
    drawJoystick();
  }

  function drawJoystick() {
    ctx.clearRect(0, 0, size, size);

    ctx.beginPath();
    ctx.arc(cx, cy, maxR + knobR * 0.35, 0, Math.PI * 2);
    ctx.fillStyle = '#0d1117';
    ctx.fill();
    ctx.lineWidth = 2;
    ctx.strokeStyle = '#30363d';
    ctx.stroke();

    ctx.beginPath();
    ctx.arc(cx, cy, maxR * 0.5, 0, Math.PI * 2);
    ctx.lineWidth = 1;
    ctx.strokeStyle = '#21262d';
    ctx.stroke();

    ctx.beginPath();
    ctx.moveTo(cx - maxR, cy);
    ctx.lineTo(cx + maxR, cy);
    ctx.moveTo(cx, cy - maxR);
    ctx.lineTo(cx, cy + maxR);
    ctx.strokeStyle = '#262c36';
    ctx.lineWidth = 1;
    ctx.stroke();

    const kx = cx + joyX * maxR;
    const ky = cy - joyY * maxR;

    if (joyX !== 0 || joyY !== 0) {
      ctx.beginPath();
      ctx.moveTo(cx, cy);
      ctx.lineTo(kx, ky);
      ctx.strokeStyle = state.estop ? '#da3633' : '#2f81f7';
      ctx.lineWidth = 3;
      ctx.stroke();
    }

    ctx.beginPath();
    ctx.arc(kx, ky, knobR, 0, Math.PI * 2);
    const grad = ctx.createRadialGradient(kx - 5, ky - 5, 4, kx, ky, knobR);
    if (state.estop) {
      grad.addColorStop(0, '#ff7b72');
      grad.addColorStop(1, '#8e1b1b');
    } else if (activePointerId !== null) {
      grad.addColorStop(0, '#58a6ff');
      grad.addColorStop(1, '#1f6feb');
    } else {
      grad.addColorStop(0, '#484f58');
      grad.addColorStop(1, '#21262d');
    }
    ctx.fillStyle = grad;
    ctx.fill();
    ctx.lineWidth = 2;
    ctx.strokeStyle = activePointerId !== null ? '#79c0ff' : '#444c56';
    ctx.stroke();
  }

  function updateFromPoint(clientX, clientY) {
    const rect = canvas.getBoundingClientRect();
    let dx = clientX - rect.left - cx;
    let dy = clientY - rect.top - cy;
    const dist = Math.hypot(dx, dy);
    if (dist > maxR) {
      dx = (dx / dist) * maxR;
      dy = (dy / dist) * maxR;
    }
    joyX = Number((dx / maxR).toFixed(3));
    joyY = Number((-dy / maxR).toFixed(3));
    drawJoystick();

    const now = performance.now();
    if (now - lastSentMs >= 45) {
      lastSentMs = now;
      sendJson({ type: 'joy', x: joyX, y: joyY });
    }
  }

  function resetJoystick() {
    activePointerId = null;
    clearInterval(holdTimer);
    holdTimer = null;
    joyX = 0;
    joyY = 0;
    drawJoystick();
    sendJson({ type: 'joy', x: 0, y: 0 });
  }

  canvas.addEventListener('touchstart', (e) => e.preventDefault(), { passive: false });
  canvas.addEventListener('touchmove', (e) => e.preventDefault(), { passive: false });

  canvas.addEventListener('pointerdown', (e) => {
    e.preventDefault();
    if (activePointerId !== null) return;
    activePointerId = e.pointerId;
    try { canvas.setPointerCapture(e.pointerId); } catch (_) {}
    updateFromPoint(e.clientX, e.clientY);
    clearInterval(holdTimer);
    holdTimer = setInterval(() => {
      if (activePointerId !== null) {
        sendJson({ type: 'joy', x: joyX, y: joyY });
      }
    }, 100);
  });

  canvas.addEventListener('pointermove', (e) => {
    if (e.pointerId !== activePointerId) return;
    e.preventDefault();
    updateFromPoint(e.clientX, e.clientY);
  });

  canvas.addEventListener('pointerup', (e) => {
    if (e.pointerId !== activePointerId) return;
    resetJoystick();
  });

  canvas.addEventListener('pointercancel', (e) => {
    if (e.pointerId !== activePointerId) return;
    resetJoystick();
  });

  window.addEventListener('blur', resetJoystick);
  window.addEventListener('resize', resizeCanvas);
  resizeCanvas();
})();
</script>
</body>
</html>
)rawliteral";
