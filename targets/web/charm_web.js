import initCharmWasm from './charm.js';

const CHARM_EVT = {
  UNLOCK: 1,
  LOCK: 2,
  PTT_START: 3,
  PTT_END: 4,
  AVATAR_TAP: 5,
  CYCLE_THEME: 6,
  OPEN_FIDGET: 7,
  EXIT_FIDGET: 8,
};

const CHARM_STATE = {
  LOCKED: 0,
  FIDGET: 5,
};

const HAPTIC_NAMES = ['TICK', 'TAP', 'UNLOCK', 'LISTEN', 'ALERT', 'POP'];
const TARGET_RATE = 16000;

/* ============================================================================
 * Web Audio Bridge (16 kHz mono PCM speaker playback + live mic downsampler)
 * ========================================================================== */

class WebAudioBridge {
  constructor(wasm) {
    this.wasm = wasm;
    this.ctx = null;
    this.micStream = null;
    this.micSource = null;
    this.micNode = null;
    this.nextPlayTime = 0;
    this.micReady = false;
    this.chunkMax = wasm._web_get_io_chunk_max();
  }

  ensureContext() {
    if (!this.ctx) {
      const AudioCtx = window.AudioContext || window.webkitAudioContext;
      this.ctx = new AudioCtx();
    }
    if (this.ctx.state === 'suspended') {
      this.ctx.resume();
    }
  }

  async enableMic() {
    this.ensureContext();
    if (this.micReady) {
      this.wasm._web_toggle_mic_mute();
      return true;
    }

    try {
      this.micStream = await navigator.mediaDevices.getUserMedia({
        audio: {
          echoCancellation: true,
          noiseSuppression: true,
          autoGainControl: true,
          channelCount: 1,
        },
      });
      this.micSource = this.ctx.createMediaStreamSource(this.micStream);

      const srcRate = this.ctx.sampleRate;
      const ratio = srcRate / TARGET_RATE;

      /* ScriptProcessorNode is universally supported without needing COOP/COEP headers */
      const proc = this.ctx.createScriptProcessor(2048, 1, 1);
      proc.onaudioprocess = (ev) => {
        const input = ev.inputBuffer.getChannelData(0);
        const outLen = Math.min(Math.floor(input.length / ratio), this.chunkMax);
        if (outLen <= 0) return;

        const micPtr = this.wasm._web_get_mic_in_ptr();
        /* Always read HEAP16 fresh after any Wasm call (memory growth safety) */
        const dst = this.wasm.HEAP16.subarray(micPtr >> 1, (micPtr >> 1) + outLen);
        for (let i = 0; i < outLen; i++) {
          const s = Math.max(-1, Math.min(1, input[Math.floor(i * ratio)]));
          dst[i] = s < 0 ? Math.round(s * 32768) : Math.round(s * 32767);
        }
        this.wasm._web_push_mic_pcm(outLen);
      };

      const silentGain = this.ctx.createGain();
      silentGain.gain.value = 0;
      this.micSource.connect(proc);
      proc.connect(silentGain);
      silentGain.connect(this.ctx.destination);
      this.micNode = proc;

      this.micReady = true;
      this.wasm._web_set_mic_muted(0);
      return true;
    } catch (err) {
      console.warn('[CHARM_WEB] Microphone unavailable:', err);
      return false;
    }
  }

  pumpSpeaker() {
    if (!this.ctx || this.ctx.state !== 'running') return;
    const count = this.wasm._web_drain_spk_pcm(this.chunkMax);
    if (count <= 0) return;

    const spkPtr = this.wasm._web_get_spk_out_ptr();
    const src = this.wasm.HEAP16.subarray(spkPtr >> 1, (spkPtr >> 1) + count);

    const buf = this.ctx.createBuffer(1, count, TARGET_RATE);
    const ch = buf.getChannelData(0);
    for (let i = 0; i < count; i++) {
      ch[i] = src[i] / 32768.0;
    }

    const node = this.ctx.createBufferSource();
    node.buffer = buf;
    node.connect(this.ctx.destination);

    const now = this.ctx.currentTime;
    if (this.nextPlayTime < now + 0.01) {
      this.nextPlayTime = now + 0.015;
    }
    node.start(this.nextPlayTime);
    this.nextPlayTime += buf.duration;
  }
}

/* ============================================================================
 * Main Emulator Bootstrap
 * ========================================================================== */

async function boot() {
  const wasm = await initCharmWasm();
  const t0 = performance.now();
  const ok = wasm._web_init(0);
  if (!ok) {
    console.error('[CHARM_WEB] Failed to initialize Muse Charm firmware');
    return;
  }

  const dispW = wasm._web_get_width();
  const dispH = wasm._web_get_height();

  const canvas = document.getElementById('oled-canvas');
  const stage = document.getElementById('device-stage');
  const sideBtn = document.getElementById('side-btn');
  const hapticToast = document.getElementById('haptic-toast');
  const meterFill = document.getElementById('meter-fill');
  const micTag = document.getElementById('mic-tag');
  const audioFlags = document.getElementById('audio-flags');
  const btnMicEnable = document.getElementById('btn-mic-enable');
  const boardLabel = document.getElementById('board-label');

  canvas.width = dispW;
  canvas.height = dispH;
  boardLabel.textContent = `Muse Charm (${dispW}x${dispH}) • LVGL 9.2 + 16kHz PCM WASM`;

  const ctx2d = canvas.getContext('2d', { alpha: false });
  const imgData = ctx2d.createImageData(dispW, dispH);
  const audio = new WebAudioBridge(wasm);

  /* Pointer -> LVGL Touch Mapping */
  let touching = false;
  function sendPointer(ev, pressed) {
    audio.ensureContext();
    if (!pressed) {
      wasm._web_set_touch(0, 0, 0);
      return;
    }
    const rect = canvas.getBoundingClientRect();
    const x = Math.max(0, Math.min(dispW - 1, Math.floor(((ev.clientX - rect.left) / rect.width) * dispW)));
    const y = Math.max(0, Math.min(dispH - 1, Math.floor(((ev.clientY - rect.top) / rect.height) * dispH)));
    wasm._web_set_touch(1, x, y);
  }

  canvas.addEventListener('pointerdown', (ev) => {
    touching = true;
    canvas.setPointerCapture(ev.pointerId);
    sendPointer(ev, true);
  });
  canvas.addEventListener('pointermove', (ev) => {
    if (touching) sendPointer(ev, true);
  });
  canvas.addEventListener('pointerup', () => {
    touching = false;
    sendPointer(null, false);
  });
  canvas.addEventListener('pointercancel', () => {
    touching = false;
    sendPointer(null, false);
  });

  /* Side Button / Fingerprint Controls */
  function setSidePressed(down) {
    audio.ensureContext();
    sideBtn.classList.toggle('active', down);
    wasm._web_set_button(down ? 1 : 0, down ? 1 : 0);
  }

  for (const el of [sideBtn, document.getElementById('btn-ptt')]) {
    el.addEventListener('pointerdown', (ev) => {
      ev.preventDefault();
      el.setPointerCapture(ev.pointerId);
      setSidePressed(true);
    });
    el.addEventListener('pointerup', () => setSidePressed(false));
    el.addEventListener('pointercancel', () => setSidePressed(false));
  }

  /* HUD Action Buttons */
  btnMicEnable.addEventListener('click', async () => {
    const enabled = await audio.enableMic();
    if (enabled) {
      btnMicEnable.classList.add('live');
      btnMicEnable.textContent = 'Toggle Mic Mute [M]';
    } else {
      btnMicEnable.textContent = 'Speaker Chimes Active';
    }
  });

  document.getElementById('btn-theme').addEventListener('click', () => {
    audio.ensureContext();
    wasm._web_trigger_event(CHARM_EVT.CYCLE_THEME);
  });

  document.getElementById('btn-fidget').addEventListener('click', () => {
    audio.ensureContext();
    const st = wasm._web_get_state();
    wasm._web_trigger_event(st === CHARM_STATE.FIDGET ? CHARM_EVT.EXIT_FIDGET : CHARM_EVT.OPEN_FIDGET);
  });

  document.getElementById('btn-echo').addEventListener('click', () => {
    audio.ensureContext();
    wasm._web_toggle_echo();
  });

  document.getElementById('btn-lock').addEventListener('click', () => {
    audio.ensureContext();
    const st = wasm._web_get_state();
    wasm._web_trigger_event(st === CHARM_STATE.LOCKED ? CHARM_EVT.UNLOCK : CHARM_EVT.LOCK);
  });

  function saveSnapshot() {
    const a = document.createElement('a');
    a.download = `muse-charm-${Date.now()}.png`;
    a.href = canvas.toDataURL('image/png');
    a.click();
  }
  document.getElementById('btn-snap').addEventListener('click', saveSnapshot);

  /* Keyboard Shortcuts (parity with macOS native emulator) */
  window.addEventListener('keydown', (ev) => {
    if (ev.repeat) return;
    const key = ev.key.toLowerCase();
    audio.ensureContext();
    if (key === ' ') {
      ev.preventDefault();
      setSidePressed(true);
    } else if (key === 'f') {
      wasm._web_set_button(0, 1);
    } else if (key === 't') {
      wasm._web_trigger_event(CHARM_EVT.CYCLE_THEME);
    } else if (key === 'g') {
      const st = wasm._web_get_state();
      wasm._web_trigger_event(st === CHARM_STATE.FIDGET ? CHARM_EVT.EXIT_FIDGET : CHARM_EVT.OPEN_FIDGET);
    } else if (key === 'l') {
      const st = wasm._web_get_state();
      wasm._web_trigger_event(st === CHARM_STATE.LOCKED ? CHARM_EVT.UNLOCK : CHARM_EVT.LOCK);
    } else if (key === 'm') {
      if (audio.micReady) wasm._web_toggle_mic_mute();
      else btnMicEnable.click();
    } else if (key === 'e') {
      wasm._web_toggle_echo();
    } else if (key === 'c') {
      wasm._web_toggle_charging();
    } else if (key === 's') {
      saveSnapshot();
    }
  });

  window.addEventListener('keyup', (ev) => {
    const key = ev.key.toLowerCase();
    if (key === ' ') {
      setSidePressed(false);
    } else if (key === 'f') {
      wasm._web_set_button(0, 0);
    }
  });

  /* Haptic Shake + Mobile Vibrate */
  let shakeFrames = 0;
  let shakeAmp = 3;
  let hapticHideTimer = null;

  function triggerHapticUI(patId) {
    const label = HAPTIC_NAMES[patId] || 'TAP';
    shakeFrames = patId === 2 || patId === 4 ? 7 : 4;
    shakeAmp = patId === 4 ? 4 : 2.5;
    hapticToast.textContent = `~ ${label}`;
    hapticToast.classList.add('visible');
    clearTimeout(hapticHideTimer);
    hapticHideTimer = setTimeout(() => hapticToast.classList.remove('visible'), 650);

    if (navigator.vibrate) {
      navigator.vibrate(patId === 2 ? [18, 30, 22] : 14);
    }
  }

  /* 60 FPS Cooperative Frame Loop */
  const fbByteLen = dispW * dispH * 4;
  function frame(now) {
    const elapsedMs = Math.floor(now - t0);
    const dirty = wasm._web_tick(elapsedMs);

    if (dirty) {
      const fbPtr = wasm._web_get_fb_ptr();
      /* Re-read HEAPU8 fresh after Wasm call */
      const src = wasm.HEAPU8.subarray(fbPtr, fbPtr + fbByteLen);
      imgData.data.set(src);
      ctx2d.putImageData(imgData, 0, 0);
    }

    audio.pumpSpeaker();

    const hap = wasm._web_consume_haptic();
    if (hap >= 0) triggerHapticUI(hap);

    if (shakeFrames > 0) {
      const dx = (shakeFrames % 2 === 0 ? 1 : -1) * shakeAmp;
      stage.style.transform = `translateX(${dx}px)`;
      shakeFrames--;
      if (shakeFrames === 0) stage.style.transform = 'translateX(0px)';
    }

    const telem = wasm._web_get_audio_telemetry();
    const lvl = telem & 0xff;
    const flags = (telem >>> 8) & 0xff;
    const micMuted = (flags & 1) !== 0;
    const vadOn = (flags & 2) !== 0;
    const echoOn = (flags & 4) !== 0;
    const playing = (flags & 8) !== 0;

    micTag.textContent = !audio.micReady ? 'MIC OFF  ' : (micMuted ? 'MIC MUTED' : 'MIC LIVE ');
    audioFlags.textContent = `VAD:${vadOn ? 'ON ' : 'OFF'} ECHO:${echoOn ? 'ON ' : 'OFF'}`;
    meterFill.style.width = `${lvl}%`;
    meterFill.classList.toggle('vad', !playing && vadOn);
    meterFill.classList.toggle('playing', playing);

    requestAnimationFrame(frame);
  }

  requestAnimationFrame(frame);
}

boot();
