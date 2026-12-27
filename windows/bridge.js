// Registered before navigation. Desktop.html reads the initial values at script start.
function startWindows() {
  const port = window.chrome.webview;
  const send = data => port.postMessage(data.join(' '));
  window.webkit = {messageHandlers: {savePet: {postMessage(json) {
    const state = JSON.parse(json);
    send(['save', state.skin, state.species, state.volume, +state.muted,
      +state.playing, state.x, state.y]);
  }}}};
  const mask = document.createElement('canvas');
  mask.width = 720;
  mask.height = 552;
  const sample = mask.getContext('2d', {willReadFrequently: true});
  let signature = '', placement = '', cursorScale = 0, active = false, announced = false;
  // Notes from other apps, so a password field can silence them and nothing else.
  const typedNotes = new Set(), typedVoices = new Set();
  let crossApp = false, paused = false;
  const cap = code => code < 0 ? `F${-code}` : String.fromCodePoint(code);
  function clearTyped() {
    for (const voice of typedVoices) {
      voice.gain.gain.cancelScheduledValues(audio.currentTime);
      voice.gain.gain.setValueAtTime(0, audio.currentTime);
      voice.osc.stop();
      voice.gain.disconnect();
      voices.delete(voice);
    }
    const onlyTyped = notes.length && notes.every(note => typedNotes.has(note));
    for (let i = notes.length - 1; i >= 0; --i)
      if (typedNotes.has(notes[i])) notes.splice(i, 1);
    if (onlyTyped) melody = null;
    typedNotes.clear(); typedVoices.clear();
  }
  function typed(anchor, code) {
    if (!crossApp || active) return;
    const beforeNotes = new Set(notes), beforeVoices = new Set(voices);
    desktopNote(String.fromCharCode(anchor), cap(code));
    for (const note of notes) if (!beforeNotes.has(note)) typedNotes.add(note);
    for (const voice of voices) if (!beforeVoices.has(voice)) typedVoices.add(voice);
  }

  // CreateIconIndirect expects a top-down, premultiplied BGRA color bitmap.
  function cursor(kind, image, x, y, scale) {
    const c = document.createElement('canvas');
    c.width = Math.max(1, Math.round(image.naturalWidth * scale));
    c.height = Math.max(1, Math.round(image.naturalHeight * scale));
    const brush = c.getContext('2d');
    brush.imageSmoothingQuality = 'high';
    brush.drawImage(image, 0, 0, c.width, c.height);
    const rgba = brush.getImageData(0, 0, c.width, c.height).data;
    let bytes = '';
    for (let i = 0; i < rgba.length; i += 4) {
      const a = rgba[i+3] / 255;
      bytes += String.fromCharCode(Math.round(rgba[i+2]*a), Math.round(rgba[i+1]*a),
        Math.round(rgba[i]*a), rgba[i+3]);
    }
    send(['cursor', kind, c.width, c.height, Math.round(x*scale), Math.round(y*scale), btoa(bytes)]);
  }

  // HTTRANSPARENT alone doesn't pass clicks to other processes. Limit the actual
  // HWND to painted scanlines. Only sample this app's canvas, never the desktop.
  function silhouette() {
    sample.clearRect(0, 0, 720, 552);
    sample.drawImage(canvas, 0, 0, 720, 552);
    const data = sample.getImageData(0, 0, 720, 552).data;
    const spans = ['mask'];
    for (let y = 0; y < 552; y += 2) {
      let start = -1, end = -1;
      for (let x = 0; x < 720; x++) {
        const i = (y * 720 + x) * 4 + 3;
        if (data[i] || data[i + 2880]) {
          if (start < 0) start = x;
          end = x + 1;
        } else if (start >= 0 && x > end + 3) {
          spans.push(y, start, end);
          start = -1;
        }
      }
      if (start >= 0) spans.push(y, start, end);
    }
    if (spans.length === 1) throw Error('Empty window mask');
    send(spans);
  }

  function rect(node) {
    if (node.hidden) return [0, 0, 0, 0];
    const r = node.getBoundingClientRect();
    return [r.left, r.top, r.right, r.bottom];
  }

  function syncWindow() {
    for (const note of typedNotes) if (!notes.includes(note)) typedNotes.delete(note);
    for (const voice of typedVoices) if (!voices.has(voice)) typedVoices.delete(voice);
    const scale = Math.min(256 / 300, s * devicePixelRatio / 1.886);
    if (scale !== cursorScale) {
      cursorScale = scale;
      cursor(1, img.finger, 120, 40, scale);
      cursor(2, img.hand, 28, 32, scale);
    }
    const current = [s, devicePixelRatio, side, turn, skin, visible, open,
      hot.startsWith('btn') ? hot : '', notes.length > 0].join(':');
    if (current !== signature) {
      silhouette();
      signature = current;
      placement = '';
    }
    // Paws, keys and floating letters change shape on each frame during a note.
    const keys = notes.length ? [pet.x - 196*s, pet.y + 90*s,
      pet.x + 196*s, pet.y + 246*s] : [0, 0, 0, 0];
    const coords = [pet.x - 360, pet.y - 276, ...rect(guide), ...keys];
    const message = ['place', Math.round(devicePixelRatio * 1000),
      ...coords.map(v => Math.round(v * devicePixelRatio))].join(' ');
    if (placement !== message) {
      placement = message;
      port.postMessage(message);
    }
    if (!announced) { send(['ready']); announced = true; }
  }

  function typing(on) {
    crossApp = on;
    if (!on) clearTyped();
    updateHint();
  }

  function updateHint() {
    desktopInput(active || crossApp);
    guide.textContent = paused ? '练琴已暂停 · 点回练琴窗继续' :
      '右键猫咪 → 跨应用打字弹琴 / 打开练琴窗';
    guide.hidden = true;
    updateGuide();
  }

  function practice(state) {
    active = state === 1;
    paused = state === 2;
    if (active) clearTyped();
    if (!active) resetNotes();
    updateHint();
  }

  function receive({data: [action, a, b, id, kind]}) {
    const x = a / devicePixelRatio, y = b / devicePixelRatio;
    switch (action) {
      case 'pointer': {
        send(['hit', id, desktopPointer(kind, x, y)]);
        break;
      }
      case 'cancel': canvas.onpointercancel(); break;
      case 'context': send(['menu', Number(desktopContext(x, y))]); break;
      case 'home': desktopHome(); break;
      case 'resize': canvas.onpointercancel(); resize(); break;
      case 'size': send(['size', desktopSize(a)]); break;
      case 'practice': practice(a); break;
      case 'typing': typing(a === 1); break;
      case 'typed': typed(a, b); break;
      case 'typedStop': clearTyped(); break;
      case 'key':
        if (active) desktopNote(String.fromCharCode(a), cap(b));
        break;
      default: throw Error('Invalid host message');
    }
  }

  function ready() {
    if (desktopError) { send(['error']); return; }
    if (!desktopReady || !lastPose || !W || !H) { requestAnimationFrame(ready); return; }
    practice(0);
    port.addEventListener('message', receive);
    // Capture the shape in the same task as draw. A separate animation callback
    // can see new control state but old pixels, or a canvas cleared by resize.
    const render = draw;
    draw = time => { render(time); syncWindow(); };
  }
  window.addEventListener('error', () => send(['error']));
  window.addEventListener('unhandledrejection', () => send(['error']));
  requestAnimationFrame(ready);
}
window.addEventListener('DOMContentLoaded', startWindows, {once: true});
