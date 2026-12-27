// Synthetic page checks, not a Windows or WebView2 integration test.
import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';

const chrome = process.argv[2];
if (!chrome) throw Error('Usage: node check.mjs "/path/to/Chrome"');
const profile = mkdtempSync(join(tmpdir(), 'moyucat-check-'));
const proc = spawn(chrome, [
  '--headless', '--remote-debugging-pipe', '--no-first-run', '--no-default-browser-check',
  '--disable-background-networking', '--disable-sync', '--disable-extensions',
  '--autoplay-policy=no-user-gesture-required', '--mute-audio', `--user-data-dir=${profile}`,
  'about:blank'
], {stdio: ['ignore', 'ignore', 'inherit', 'pipe', 'pipe']});
const exited = once(proc, 'exit');
const pending = new Map();
let next = 0, buffer = '';
proc.stdio[4].setEncoding('utf8');
proc.stdio[4].on('data', chunk => {
  buffer += chunk;
  while (buffer.includes('\0')) {
    const n = buffer.indexOf('\0');
    const reply = JSON.parse(buffer.slice(0, n));
    buffer = buffer.slice(n+1);
    if (!pending.has(reply.id)) continue;
    pending.get(reply.id)(reply);
    pending.delete(reply.id);
  }
});
function rpc(method, params = {}, sessionId) {
  const id = ++next;
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(Error('Timeout: ' + method)), 18000);
    pending.set(id, reply => {
      clearTimeout(timer);
      if (reply.error) reject(Error(JSON.stringify(reply.error)));
      else resolve(reply.result);
    });
    proc.stdio[3].write(JSON.stringify({id, method, params, sessionId}) + '\0');
  });
}

function mockHost(size, state) {
  const events = window.testEvents = {errors: []};
  const host = {
    addEventListener(name, handler) { if (name === 'message') window.toPet = handler; },
    postMessage(message) {
      const [type, ...values] = message.split(' ');
      if (type === 'mask' && !values.length) events.errors.push('empty mask');
      if (type === 'cursor') {
        events['cursor'+values[0]] = [...values.slice(1,5).map(Number), atob(values[5])];
      } else events[type] = values.map(Number);
    }
  };
  Object.defineProperty(window.chrome, 'webview', {value: host});
  if (size) window.initialPetSize = size;
  if (state) window.initialPet = state;
}

async function pageChecks(size, state) {
  function check(ok, message) { if (!ok) throw Error(message); }
  const frame = () => new Promise(r => requestAnimationFrame(r));
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  let seq = 0;
  const events = window.testEvents;
  for (let i = 0; i < 300 && !events.ready && !events.error; i++) await frame();
  check(events.ready && !events.error && !events.errors.length, 'art or bridge not ready');
  check(sizePercent === (size || 80) && !inputActive && !audio && !notes.length, 'initial state');
  check(names[1].length === 9 && names[2].length === 9 &&
    Object.keys(art).every(k => img[k].naturalWidth > 0), 'art assets');
  const msg = (...data) => window.toPet({data});
  function pointer(kind, x, y) {
    msg('pointer', Math.round(x*devicePixelRatio), Math.round(y*devicePixelRatio), ++seq, kind);
    check(events.hit[0] === seq, 'stale pointer');
    return events.hit[1];
  }
  function click([x,y]) {
    for (const k of [0,1,2]) pointer(k, pet.x + s*x, pet.y + s*y);
  }
  function region() {
    check(events.mask.length > 0 && events.mask.length % 3 === 0, 'empty or malformed mask');
    check(events.place.length === 11 && events.place[0] === Math.round(devicePixelRatio*1000), 'placement');
    check(Math.abs(events.place[1]/devicePixelRatio - (pet.x-360)) < 1, 'horizontal placement');
    check(Math.abs(events.place[2]/devicePixelRatio - (pet.y-276)) < 1, 'vertical placement');
    const coverage = new Uint8Array(720 * 552);
    for (let i = 0; i < events.mask.length; i += 3) {
      const [y,l,r] = events.mask.slice(i, i+3);
      check(y >= 0 && y <= 550 && l >= 0 && r <= 720 && l < r, 'invalid mask span');
      for (let row = y; row <= y+1; ++row) coverage.fill(1, row*720+l, row*720+r);
    }
    check(!coverage[0] && coverage[276*720+360], 'desktop hole / bowl center');
    const pixels = ctx.getImageData(0,0,canvas.width,canvas.height).data;
    for (let y=0; y<canvas.height; y+=2) for (let x=0; x<canvas.width; x+=2) {
      if (pixels[(y*canvas.width+x)*4+3] < 100) continue;
      const u = Math.floor(x/dpr), v = Math.floor(y/dpr);
      if (notes.length && Math.abs(u-360) <= 196*s+1 && v > 276+90*s-1) continue;
      const i = v*720+u;
      check(coverage[i] || coverage[i-1] || coverage[i+1] || coverage[i-720] || coverage[i+720],
        `mask clips painted content at ${u},${v}`);
    }
  }
  function verifyCursors() {
    check(!document.querySelector('#hand'), 'extra hand overlay');
    const f = Math.min(256/300, s*devicePixelRatio/1.886);
    for (const [key,nw,nh,tx,ty] of [['cursor1',240,300,120,40],['cursor2',234,258,28,32]]) {
      const [w,h,x,y,pixels] = events[key];
      check(w === Math.round(nw*f) && h === Math.round(nh*f) && pixels.length === 4*w*h &&
            x === Math.round(tx*f) && y === Math.round(ty*f), 'cursor bounds / hotspot '+key);
      let painted = 0;
      for (let i=3;i<pixels.length;i+=4) {
        const a = pixels.charCodeAt(i);
        if (a > 200) painted++;
        check(pixels.charCodeAt(i-1) <= a && pixels.charCodeAt(i-2) <= a &&
              pixels.charCodeAt(i-3) <= a, 'cursor premultiplication');
      }
      check(painted > w*h*.05 && painted < w*h*.9, 'blank or opaque cursor');
    }
  }
  function checkSave() {
    const expected = [skin,species,previous,+muted,+playing,pet.x/W,pet.y/H];
    check(events.save && events.save.length === 7 &&
      events.save.every((n,i) => n === expected[i]), 'preference message');
  }
  region();
  verifyCursors();
  if (state) {
    check(skin === state.skin && species === state.species && muted === state.muted &&
      playing === state.playing && volume === state.volume && previous === volume, 'restored preferences');
    check(pet.x >= 194*s && pet.x <= W-194*s && pet.y >= 192*s && pet.y <= H-246*s, 'screen clamp');
    if (state.x > .2 && state.x < .8) check(Math.abs(pet.x/W-state.x)<.0001 &&
      Math.abs(pet.y/H-state.y)<.0001, 'relative position');
    const start = [pet.x,pet.y];
    msg('resize');
    check(start[0] === pet.x && start[1] === pet.y && !events.save, 'resize must not re-home');
    msg('key',65,65); check(!notes.length, 'no practice on restore');
    msg('home'); checkSave();
    pointer(0,pet.x,pet.y); click(btn(0)); click(slot(muteAngle));
    check(!muted && volume === state.volume, 'restore previous volume'); checkSave();
    return {restored:true, width:W, height:H, size, volume, skin, species, playing, start};
  }
  check(!skin && species===8 && playing && volume===.6 && !muted, 'default pet');
  const alphas = {};
  for (let i=3, data=bc.getImageData(0,0,768,818).data; i<data.length; i+=4) {
    const a=data[i]; alphas[a]=(alphas[a]||0)+1;
  }
  const water = (alphas[178]||0) + (alphas[179]||0), glass = (alphas[140]||0) + (alphas[141]||0);
  check(water > 10000 && glass > 1000 && alphas[255] > 10000 && alphas[0] > 10000, 'layer opacities');
  check(!pointer(0,1,1), 'desktop pass-through');
  for (let i=0;i<60;i++) followPointer(32);
  check(fish.x < 0 && fish.y < 0, 'desktop mapping top left');
  pointer(0,W-1,H-1);
  for (let i=0;i<60;i++) followPointer(32);
  check(fish.x > 0 && fish.y > 100, 'desktop mapping bottom right');
  check(pointer(0,pet.x,pet.y) === 1 && !reaction && !audio, 'finger or hover');
  msg('context', 1, 1);
  check(!events.menu[0], 'empty desktop context');
  click([0,-125]);
  check(!reaction && !audio && !events.save, 'blank glass');
  const effects = [];
  if (!size) {
    const peak = meter => {
      const samples = new Float32Array(meter.fftSize);
      meter.getFloatTimeDomainData(samples);
      return Math.max(...samples.map(Math.abs));
    };
    function select(i) {
      click(btn(2));
      for (let n=0;n<2 && pages[2] !== Math.floor(i/3)*3;n++) click(slot(34));
      click(slot(itemAngle(i%3))); click(btn(2));
      check(species===i && !reaction && !effect, 'clear old partner '+i);
      checkSave();
    }
    const unique = new Set(sounds);
    check(unique.size === 9 && masks.length === 9, 'partner masks and distinct sounds');
    for (const i of [8,0,1,2,3,4,5,6,7]) {
      if (i !== 8) select(i);
      fish.x = fish.y = 0;
      const origin = [pet.x,pet.y];
      click([0,0]);
      check(reaction && effect && !notes.length && !voices.size && species===i, 'partner hit '+i);
      const current = effect, pose = reaction;
      check(current.node.buffer.length*2 === atob(sounds[i]).length, 'wrong audio clip');
      const meter = audio.createAnalyser(); meter.fftSize = 16384; master.connect(meter);
      click([0,0]);
      check(effect===current && reaction===pose && pet.x===origin[0] && pet.y===origin[1], 'retrigger');
      await sleep(310);
      effects.push(peak(meter));
      check(audio.state === 'running' && effects.at(-1) > .001 && fish.y !== 0 &&
        last > pose.start && !events.error && reaction, 'motion and sound '+i);
      if (i===8) {
        await sleep(840); check(!reaction, 'clownfish return');
      } else if (i===3) {
        click(btn(0)); click(slot(muteAngle)); check(muted && !effect, 'mute effect'); checkSave();
        await sleep(440); check(peak(meter)<.0001, 'muted sound tail');
        select(4); fish.x = fish.y = 0; click([0,0]);
        check(reaction && !effect, 'muted animation');
        click(btn(0)); click(slot(muteAngle)); click(btn(0));
        await sleep(550);
      } else {
        select((i+1)%9);
        await sleep(420); check(peak(meter)<.0001, 'switched sound tail '+i);
      }
      master.disconnect(meter);
    }
    select(8);
    fish.x = fish.y = 0;
    msg('context',pet.x*devicePixelRatio,pet.y*devicePixelRatio);
    check(events.menu[0] && !reaction && !effect, 'right-click must not activate');
    pointer(0,pet.x,pet.y); click(btn(0)); click(slot(railBottom-8)); click(btn(0));
    await sleep(575);
    fish.x = fish.y = 0; click([0,0]);
    const quiet = audio.createAnalyser(); quiet.fftSize = 16384; master.connect(quiet);
    await sleep(310);
    const ratio = peak(quiet)/effects[0];
    check(effect && ratio > .2 && ratio < .65 && Math.abs(ratio-volume/.6)<.08,
      'partner audio must share the volume slider');
    master.disconnect(quiet); select(8);
    fish.x = fish.y = 0;
    pointer(1,pet.x,pet.y); pointer(0,W*.45,H*.46); pointer(2,W*.45,H*.46);
    check(!reaction && !effect && Math.abs(pet.x-W*.45)<1, 'dragging fish must not activate');
    checkSave();
  }
  for (const percent of [80,125,100]) {
    msg('size', percent);
    check(events.size[0] === percent && sizePercent === percent, 'resize');
    if (percent === 80) check(Math.abs(s*controlScale() -
      Math.max(.01,Math.min(.67,W/940,H/580))*2/3) < 1e-6, 'small controls');
    for (const [x,y] of [[1,1],[W-1,1],[1,H-1],[W-1,H-1],[1,H/2],[W-1,H/2]]) {
      pointer(0,pet.x,pet.y);
      pointer(1,pet.x,pet.y);
      check(pointer(0,x,y) === 1, 'drag cursor');
      pointer(2,x,y);
      checkSave();
      check(side === (x === 1 ? 1 : -1), 'drag to edge');
      pointer(0,pet.x,pet.y);
      for (let b=0;b<3;b++) {
        const [u,v] = btn(b);
        check(pointer(0,pet.x+u*s,pet.y+v*s) === 2, 'button cursor');
      }
      click(btn(0));
      await frame(); await frame();
      check(open === 0 && !guide.hidden && guide.textContent.includes('练琴窗'), 'Windows hint');
      region();
      verifyCursors();
      const [mx,my] = slot(muteAngle);
      check(pointer(0,pet.x+mx*s,pet.y+my*s)===2, 'panel cursor');
      const r=guide.getBoundingClientRect();
      check(r.left >= 0 && r.top >= 0 && r.right <= W && r.bottom <= H, 'hint bounds');
      check(!pointer(0,r.left+r.width/2,r.top+r.height/2), 'hint passes clicks');
      click(slot(muteAngle)); check(muted, 'mute');
      click(slot(muteAngle)); check(!muted, 'unmute');
      click(slot(railBottom-5)); check(volume > 0 && volume < .25, 'volume'); checkSave();
      msg('context', pet.x*devicePixelRatio, pet.y*devicePixelRatio);
      check(events.menu[0] && guide.hidden, 'bowl context');
    }
  }
  msg('home');
  pointer(0,pet.x,pet.y);
  for (const panel of [1,2]) {
    click(btn(panel));
    if (panel === 2) {
      check(species === 8 && names[2][species] === '小丑鱼' && pages[2] === 6, 'clownfish page');
      click(slot(34));
    }
    for (let i=0;i<9;i++) {
      if (i && i%3 === 0) click(slot(34));
      click(slot(itemAngle(i%3)));
      check(selectedItem() === i, `panel ${panel} option ${i}`);
      await frame(); await frame();
      region();
    }
  }
  click(btn(0));
  resetNotes();
  msg('key',65,65); check(!notes.length, 'practice disabled by default');
  msg('practice',1); check(inputActive && guide.hidden, 'practice on');
  const peaks=[];
  for (const mode of [true,false]) {
    if (playing !== mode) click(slot(34));
    check(playing === mode, 'sound mode');
    muted = true;
    const keys = Array.from('ABCDEFGHIJKLMNOPQRSTUVWXYZ', a => [a,a]);
    keys.push(['Q','1'],['T','5'],['Y','6'],['Y','␣'],['I','←'],['P','↩'],['P','\\'],['O','⌃'],
              ['Q','⇧'],['T','F6'],['Y','F7'],['O','F20'],['P','⌤']);
    keys.push(['Q','⎋'],['Q','⇥'],['Q','⇪']);
    // The practice window and other apps must play the same key the same way.
    for (const source of ['key','typed']) {
      msg('practice',Number(source === 'key')); msg('typing',Number(source === 'typed'));
      for (const [anchor,cap] of keys) {
        msg(source,anchor.charCodeAt(0),cap.length>1 ? -Number(cap.slice(1)) : cap.codePointAt(0));
        const note=notes.at(-1);
        const left='QWERTASDFGZXCVB'.includes(anchor);
        check(note.letter === cap && (note.hand===0)===left && Number.isFinite(note.pitch) &&
          (mode || note.pitch===typingPitch[anchor]) && (keyX[note.column] < 0) === left, `${source} hand ${cap}`);
      }
      resetNotes();
    }
    msg('typing',0); msg('practice',1);
    muted=false; updateVolume();
    // Reference phrase without a phrase break.
    const phrase = 'TYGHBNALTY';
    const caps = 'TYGHBNAL56';
    const expected = mode ? [4,9,7,4,9,7,12,7,4,0] : [0,2,2,2,2,4,7,7,0,2];
    for (const source of ['key','typed']) {
      msg('practice',Number(source === 'key')); msg('typing',Number(source === 'typed'));
      for (const [i, cap] of [...phrase].entries()) {
        const before = new Set(voices);
        const glyph = caps[i];
        msg(source,cap.charCodeAt(0),glyph.charCodeAt(0));
        const note = notes.at(-1), voice = [...voices].find(v => !before.has(v));
        check(note.letter === glyph && note.hand === i%2 && note.pitch === expected[i] && voice &&
          Math.abs(voice.osc.frequency.value - 261.63*2**(expected[i]/12)) < .001,
          `Mac ${mode ? 'melody' : 'fixed pitch'} ${source} ${cap} at ${i}`);
      }
      resetNotes();
    }
    msg('typing',0); msg('practice',1);
    msg('key',65,65);
    const meter=audio.createAnalyser();
    master.connect(meter);
    await sleep(95);
    const samples=new Float32Array(meter.fftSize);
    meter.getFloatTimeDomainData(samples);
    const peak=Math.max(...samples);
    check(audio.state === 'running' && peak > .0001, 'silent audio');
    peaks.push(peak);
    master.disconnect(meter);
  }
  msg('practice',2); msg('key',90,90);
  check(!inputActive && !notes.length && !events.error && !events.errors.length &&
        guide.textContent.includes('已暂停'), 'practice suspended or bridge error');
  msg('practice',0); msg('key',90,90);
  check(!notes.length && guide.textContent.includes('跨应用打字弹琴') &&
    guide.textContent.includes('打开练琴窗'), 'hint offers both Windows input modes');
  const type = cap => msg('typed',cap.charCodeAt(0),cap.charCodeAt(0));
  type('A'); check(!notes.length, 'keys from other apps are ignored while the switch is off');
  msg('typing',1);
  msg('practice',2);
  check(inputActive && guide.hidden, 'switching to another app does not show a paused practice hint');
  msg('practice',0);
  type('L'); check(notes.length === 1 && notes[0].letter === 'L', 'a key in another app shows its cap');
  msg('typing',0); type('A');
  check(!notes.length && !inputActive, 'switching off clears notes and restores the hint');
  msg('typing',1);
  const meter = audio.createAnalyser();
  meter.fftSize = 512;
  master.connect(meter);
  const peak = () => {
    const samples = new Float32Array(meter.fftSize);
    meter.getFloatTimeDomainData(samples);
    return Math.max(...samples.map(Math.abs));
  };
  await sleep(80);
  check(!peak(), 'silent before an isolated key');
  const beforeTyped = new Set(voices);
  type('H');
  const typedSound = [...voices].filter(voice => !beforeTyped.has(voice));
  await sleep(60);
  check(typedSound.length && peak() > .0001, 'a key in another app reaches audio output');
  msg('typedStop');
  await sleep(60);
  check(!notes.length && !peak() && typedSound.every(voice => !voices.has(voice)),
    'a sensitive field clears the cap, paw and output signal');
  master.disconnect(meter);
  type('H'); check(notes.length === 1, 'an ordinary field resumes by itself');
  msg('practice',1); type('H');
  check(!notes.length, 'keys from other apps cannot duplicate focused practice');
  const beforePractice = new Set(voices);
  msg('key',65,65);
  const practiceSound = [...voices].filter(voice => !beforePractice.has(voice));
  msg('typedStop');
  check(notes.length === 1 && notes[0].letter === 'A' &&
    practiceSound.length && practiceSound.every(voice => voices.has(voice) && !voice.released),
    'a sensitive field elsewhere preserves foreground practice notes and voices');
  msg('practice',0); msg('typing',0);
  msg('size',125); pointer(0,pet.x,pet.y);
  pointer(1,pet.x,pet.y); pointer(0,W*.42,H*.47); pointer(2,W*.42,H*.47);
  pointer(0,pet.x,pet.y); click(btn(2)); click(slot(0)); click(btn(0));
  const savedVolume = previous;
  click(slot(railBottom+3));
  check(muted && !volume && previous===savedVolume, 'retain last positive volume'); checkSave();
  const [cat,partner,level,silent,mode,x,y]=events.save;
  if (!size) {
    // Sample the actual body layer, before the fish or floating key caps can cover it.
    const belly = () => bc.getImageData(368,615,32,30).data;
    for (let coat=0; coat<9; coat++) {
      skin=coat;
      resetNotes();
      await frame();
      const idle = belly();
      for (const keys of ['Q','T','Y','QY','TY']) {
        resetNotes();
        for (const key of keys) desktopNote(key);
        await frame();
        check(lastPose.slice(0,2).replaceAll('-','').length === keys.length, `missing pose for ${keys}`);
        check(belly().every((value,i) => Math.abs(value-idle[i]) <= (skin===2 ? 0 : 3)),
          `underwater coat changed for skin ${skin}, keys ${keys}`);
        if (keys.includes('Q')) {
          check(bc.getImageData(296,668,1,1).data[3] < 10, `fill below bowl rim for skin ${skin}`);
        }
      }
      resetNotes();
      skin=cat;
    }
  }
  return {W,H,dpr:devicePixelRatio, size:size||80, water, glass, opaque:alphas[255], peaks,effects,
    state:{skin:cat,species:partner,volume:level,muted:!!silent,playing:!!mode,x,y},
    illustrations:Object.keys(art).length};
}

try {
  const {targetId} = await rpc('Target.createTarget', {url:'about:blank'});
  const {sessionId} = await rpc('Target.attachToTarget', {targetId, flatten:true});
  const run = (method,params) => rpc(method,params,sessionId);
  await run('Page.enable');
  const bridge = readFileSync(new URL('bridge.js', import.meta.url), 'utf8');
  let saved;
  for (const [width,height,deviceScaleFactor,size,restore] of [
    [1366,728,1,0],[1536,824,1.25,100],[1200,760,2,125],[960,600,1.5,125,1],[640,460,1,80,2],
    [1920,1040,1,80,2],[2048,1120,1.25,100,1],[1706,922,1.5,125,2],
    [1220,1024,1,100,1],[1080,1880,1.5,80,2],[920,640,1.5,100,1],[1536,824,1.25,125,3]
  ]) {
    const state = restore===3 ? {skin:8,species:3,volume:.35,muted:true,playing:false,x:.94,y:.94} :
      restore===2 ? {...saved,x:1,y:0} : restore ? saved : null;
    await run('Emulation.setDeviceMetricsOverride', {width,height,deviceScaleFactor,mobile:false});
    const url = new URL('../build/Desktop.html', import.meta.url);
    url.search = `case=${width}`;
    const {identifier} = await run('Page.addScriptToEvaluateOnNewDocument', {source:
      `if(window===top && location.href===${JSON.stringify(String(url))}){\n`+
      `(${mockHost})(${size},${JSON.stringify(state)});\n${bridge}\n}`});
    await run('Page.navigate', {url:String(url)});
    for (let i=0;i<200;i++) {
      const {result} = await run('Runtime.evaluate', {expression:
        `location.search==='?case=${width}' && typeof desktopReady!=='undefined' && desktopReady && !!lastPose`});
      if (result.value) break;
      if (i===199) throw Error('Page load timeout');
      await new Promise(r => setTimeout(r,30));
    }
    const {result,exceptionDetails} = await run('Runtime.evaluate', {
      expression:`(${pageChecks})(${size},${JSON.stringify(state)})`, awaitPromise:true, returnByValue:true
    });
    if (exceptionDetails) throw Error(exceptionDetails.exception?.description || exceptionDetails.text);
    if (!restore) saved = result.value.state;
    await run('Page.removeScriptToEvaluateOnNewDocument', {identifier});
    console.log('PASS', result.value);
  }
} finally {
  if (proc.exitCode === null) await rpc('Browser.close');
  await exited;
  rmSync(profile, {recursive:true, force:true});
}
