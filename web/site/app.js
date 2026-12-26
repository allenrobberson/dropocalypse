// Dropocalypse for the web: the page around the visuals.
//
// Everything on the canvas is drawn by the desktop app's own C++ renderer, compiled to
// WebAssembly (see web/README.md). This file is the toolbar, the sound sources, logos and recording.
"use strict";
{
const $ = (id) => document.getElementById(id);
const stage = $("stage"), bar = $("bar"), panel = $("panel"), player = $("player");
const small = matchMedia("(max-width: 760px)");
const phone = /Android|iPhone|iPad|iPod/.test(navigator.userAgent) || (navigator.maxTouchPoints > 1 && /Mac/.test(navigator.platform));
const canShareSound = !phone && !!navigator.mediaDevices?.getDisplayMedia;
const RELEASES = "https://github.com/allenrobberson/dropocalypse/releases/latest";
let M, call;            // the compiled app, and its functions by name

/** Builds an element: el("button", { class: "key", onclick }, "Text", otherElement). Text is never read as HTML. */
function el(tag, props = {}, ...children) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (v === undefined || v === false) continue;
    if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else if (k === "class") e.className = v;
    else e.setAttribute(k, v === true ? "" : v);
  }
  e.append(...children.filter((c) => c !== undefined && c !== false));
  return e;
}

let toastTimer;
function toast(text, seconds = 5) {
  $("toast").textContent = text;
  $("toast").classList.add("show");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => $("toast").classList.remove("show"), seconds * 1000);
}

// ---- Settings, remembered between visits -------------------------------------------------------

const SLIDERS = {
  pulse: ["Pulse", 0, 1.5], squash: ["Squash & stretch", 0, 1.5], bounce: ["Bounce", 0, 1.5],
  slide: ["Slide", 0, 1.5], wobble: ["Wobble", 0, 1.5],
  layerWave: ["Wave", 0, 100], layerExplode: ["Explode", 0, 100], layerBands: ["Bands", 0, 100],
  layerScatter: ["Scatter", 0, 100],
  logoSize: ["Size (all)", 0.08, 2.4], glow: ["Glow", 0, 1.5], logoTint: ["Color tint", 0, 1],
  sensitivity: ["Sensitivity", 0.2, 4], beatThreshold: ["Beat threshold", 1.1, 2.2],
  beatFlash: ["Beat flash", 0, 1], brightness: ["Brightness", 0.4, 1.6],
  cycleSeconds: ["Change style every", 5, 360],
};
const SWITCHES = { autoCycle: 1, showLogo: 1, logoTrails: 1 };
const get = (name) => call.get(name);
let defaults = {};
let saved = {};
try { saved = JSON.parse(localStorage.getItem("dropocalypse") || "{}") || {}; } catch { /* private window */ }

function save() {
  const s = { style: call.style(), skip: [], portrait: document.body.classList.contains("portrait") };
  for (const name in { ...SLIDERS, ...SWITCHES }) s[name] = get(name);
  for (let i = 0; i < call.styleCount(); i++) if (call.styleKind(i) < 2 && !call.inCycle(i)) s.skip.push(i);
  try { localStorage.setItem("dropocalypse", JSON.stringify(s)); } catch { /* private window */ }
}
let saveTimer;
function saveSoon() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(save, 400);
}
function set(name, value) {
  call.set(name, value);
  saveSoon();
}
function restore() {
  for (const name in { ...SLIDERS, ...SWITCHES }) defaults[name] = get(name);
  for (const [name, [, lo, hi]] of Object.entries(SLIDERS))
    if (Number.isFinite(saved[name])) call.set(name, Math.min(hi, Math.max(lo, saved[name])));
  for (const name in SWITCHES) if (name in saved) call.set(name, saved[name] ? 1 : 0);
  if (Array.isArray(saved.skip)) for (const i of saved.skip) if (Number.isInteger(i)) call.setInCycle(i, 0);
  if (Number.isInteger(saved.style)) call.setStyle(saved.style < call.styleCount() ? saved.style : 0);
  document.body.classList.toggle("portrait", !!saved.portrait);
}

// ---- Drawing -----------------------------------------------------------------------------------

let quality = 1, slowFrames = 0, lastFrame = 0, shownStyle = -1, recordSize = null;

function fitCanvas() {
  if (recordSize) return;
  const box = $("view").getBoundingClientRect();
  let w = box.width, h = box.height;
  if (document.body.classList.contains("portrait")) {
    w = Math.min(w, h * 9 / 16);
    h = w * 16 / 9;
  }
  const limit = phone ? 1280 : 1920;
  const scale = Math.min(devicePixelRatio || 1, limit / Math.max(w, h)) * quality;
  const cw = Math.max(16, Math.round(w * scale)), ch = Math.max(16, Math.round(h * scale));
  if (stage.width !== cw || stage.height !== ch) {
    stage.width = cw;
    stage.height = ch;
  }
}

function frame(now) {
  requestAnimationFrame(frame);
  const ms = now - lastFrame;
  lastFrame = now;
  // A slow graphics chip gets a smaller picture rather than a jerky one.
  if (ms < 500 && !recordSize) {
    slowFrames = ms > 28 ? slowFrames + 1 : Math.max(0, slowFrames - 0.5);
    if (slowFrames > 45 && quality > 0.45) {
      quality *= 0.75;
      slowFrames = 0;
    }
  }
  if (!sound.kind) previewSound(ms);
  if (tour) placeTip();
  fitCanvas();
  call.frame(stage.width, stage.height);
  if (call.style() !== shownStyle) {
    shownStyle = call.style();
    $("style-name").textContent = call.styleName(shownStyle);
    markStyle();
    saveSoon();
  }
}

function step(by) {
  const n = call.styleCount();
  call.setStyle((call.style() + by + n) % n);
}

// ---- Sound -------------------------------------------------------------------------------------

const sound = { kind: "", context: null, tap: null, out: null, node: null, stream: null, label: "", demo: null };
let heap = 0;
const HEAP_SAMPLES = 4096;

function feed(samples) {
  for (let i = 0; i < samples.length; i += HEAP_SAMPLES) {
    const part = samples.subarray(i, i + HEAP_SAMPLES);
    M.HEAPF32.set(part, heap >> 2);
    call.audio(heap, part.length);
  }
}

// Until a source is picked the visuals dance to the demo beat, silently.
const preview = { data: null, rate: 0, at: 0 };
async function loadDemo() {
  const bytes = await (await fetch("demo.mp3")).arrayBuffer();
  const offline = new OfflineAudioContext(1, 1, 44100);
  sound.demo = await offline.decodeAudioData(bytes);
  preview.data = sound.demo.getChannelData(0);
  preview.rate = sound.demo.sampleRate;
}
const BAR = 4 * 60 / 126;               // the demo is 126 beats a minute: loop 16 whole bars
const LOOP = [BAR, BAR * 17];
function previewSound(ms) {
  if (!preview.data) return;
  call.audioRate(preview.rate);
  const count = Math.floor(Math.min(ms, 100) / 1000 * preview.rate);
  const end = Math.floor(LOOP[1] * preview.rate);
  if (preview.at + count >= end) preview.at = Math.floor(LOOP[0] * preview.rate);
  feed(preview.data.subarray(preview.at, preview.at + count));
  preview.at += count;
}

async function openSound() {
  if (!sound.context) {
    const context = new (window.AudioContext || window.webkitAudioContext)({ latencyHint: "interactive" });
    context.resume();                    // must start inside the click
    await context.audioWorklet.addModule("audio-worklet.js");
    sound.tap = new AudioWorkletNode(context, "tap", { numberOfOutputs: 1 });
    sound.tap.port.onmessage = (e) => { if (sound.kind) feed(e.data); };
    sound.tap.connect(context.destination);   // silent; it only keeps the tap running
    sound.out = context.createMediaStreamDestination();   // what recordings hear
    sound.context = context;
  }
  await sound.context.resume();
  return sound.context;
}

function stopSound() {
  sound.node?.disconnect();
  if (sound.kind === "demo") sound.node.stop();
  if (sound.kind === "file") player.pause();
  if (sound.stream) for (const t of sound.stream.getTracks()) t.stop();
  Object.assign(sound, { kind: "", node: null, stream: null, label: "" });
}

function useNode(kind, node, label, audible) {
  call.audioRate(sound.context.sampleRate);
  sound.kind = kind;
  sound.node = node;
  sound.label = label;
  node.connect(sound.tap);
  node.connect(sound.out);
  if (audible) node.connect(sound.context.destination);
  begin();
}

let fileNode = null, songs = [], song = 0;
function playSong(i) {
  song = (i + songs.length) % songs.length;
  if (player.src) URL.revokeObjectURL(player.src);
  player.src = URL.createObjectURL(songs[song]);
  sound.label = songs[song].name;
  player.play().catch(() => toast("This browser can't play " + songs[song].name + ". Try an MP3 or M4A."));
  refresh("music");
}
player.addEventListener("ended", () => playSong(song + 1));

const starters = {
  async demo() {
    if (!sound.demo) throw new Error("The demo beat didn't load. Check your connection and try again.");
    const context = await openSound();
    stopSound();
    const node = context.createBufferSource();
    node.buffer = sound.demo;
    node.loop = true;
    [node.loopStart, node.loopEnd] = LOOP;
    node.start();
    useNode("demo", node, "Demo beat", true);
  },
  async file() { $("pick-music").click(); },
  async songs(files) {
    const context = await openSound();
    stopSound();
    fileNode ||= context.createMediaElementSource(player);
    songs = files;
    useNode("file", fileNode, files[0].name, true);
    playSong(0);
  },
  async mic(id) {
    if (!navigator.mediaDevices?.getUserMedia) throw new Error("This browser can't use a microphone here.");
    const opened = openSound();
    const audio = { echoCancellation: false, noiseSuppression: false, autoGainControl: false };
    if (typeof id === "string") audio.deviceId = { exact: id };
    const stream = await navigator.mediaDevices.getUserMedia({ audio });
    const context = await opened;
    stopSound();
    sound.stream = stream;
    watch(stream);
    useNode("mic", context.createMediaStreamSource(stream), stream.getAudioTracks()[0].label || "Microphone", false);
  },
  async tab() {
    const opened = openSound();
    const stream = await navigator.mediaDevices.getDisplayMedia({
      video: true,
      audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false, suppressLocalAudioPlayback: false },
      systemAudio: "include", selfBrowserSurface: "exclude",
    });
    const context = await opened;
    if (!stream.getAudioTracks().length) {
      for (const t of stream.getTracks()) t.stop();
      throw new Error("No sound was shared. Pick a tab or your whole screen, and turn on the “share audio” switch.");
    }
    for (const t of stream.getVideoTracks()) t.enabled = false;   // only the sound is used
    stopSound();
    sound.stream = stream;
    watch(stream);
    useNode("tab", context.createMediaStreamSource(stream), "Shared sound", false);
  },
};
function watch(stream) {
  stream.getAudioTracks()[0].addEventListener("ended", () => {
    if (sound.stream !== stream) return;
    stopSound();
    toast("The sound stopped being shared. Open Music to pick another source.");
    refresh("music");
  });
}

async function start(kind, arg) {
  try {
    await starters[kind](arg);
    refresh("music");
  } catch (e) {
    if (e.name === "NotAllowedError")
      toast(kind === "mic" ? "The microphone is blocked. Allow it in your browser's site settings, then try again."
                           : "Nothing was shared.");
    else if (e.name === "NotFoundError") toast("No microphone was found.");
    else toast(e.message || "That didn't work. Try another source.");
  }
}

let wakeLock = null;
async function keepAwake() {
  try { if (sound.kind && !document.hidden) wakeLock = await navigator.wakeLock?.request("screen"); } catch { /* not allowed now */ }
}
document.addEventListener("visibilitychange", keepAwake);

/** Leaves the first screen. */
function begin() {
  const first = document.body.classList.contains("starting");
  $("start").hidden = true;
  bar.hidden = false;
  document.body.classList.remove("starting");
  keepAwake();
  stirred();
  if (first && !tourSeen()) startTour();
}

// ---- Logos and text ----------------------------------------------------------------------------

const COLORS = [["White", "#ffffff"], ["Pink", "#ff3ea5"], ["Cyan", "#2ee6ff"], ["Gold", "#ffc83d"], ["Lime", "#9bff3a"], ["Purple", "#a65cff"]];
const FONTS = [["Bold", "700 200px Arial, 'Helvetica Neue', Roboto, sans-serif"], ["Heavy", "900 200px 'Arial Black', Impact, Roboto, sans-serif"],
  ["Serif", "700 200px Georgia, 'Times New Roman', serif"], ["Mono", "700 200px Menlo, Consolas, 'Courier New', monospace"]];
const MAX_ITEMS = 4;
let items = [];     // { kind, name, text, font, color, scale, canvas, bytes, opaque, clear }

const pngOf = async (canvas) => new Uint8Array(await (await new Promise((ok) => canvas.toBlob(ok, "image/png"))).arrayBuffer());

function drawText(item) {
  const canvas = document.createElement("canvas"), c = canvas.getContext("2d");
  const font = FONTS[item.font][1], text = item.text.trim() || " ";
  c.font = font;
  const size = Math.min(200, 200 * 2300 / Math.max(1, c.measureText(text).width));
  const sized = font.replace("200px", size + "px");
  c.font = sized;
  canvas.width = Math.ceil(c.measureText(text).width + size * 0.5);
  canvas.height = Math.ceil(size * 1.7);
  c.font = sized;
  c.textAlign = "center";
  c.textBaseline = "middle";
  c.lineJoin = "round";
  c.lineWidth = size / 9;
  c.strokeStyle = "rgba(0,0,0,.75)";
  c.fillStyle = COLORS[item.color][1];
  c.strokeText(text, canvas.width / 2, canvas.height / 2);
  c.fillText(text, canvas.width / 2, canvas.height / 2);
  return canvas;
}

/** Runs one of the app's pixel functions over a canvas and returns its answer. */
function withPixels(canvas, run, writeBack) {
  const c = canvas.getContext("2d"), image = c.getImageData(0, 0, canvas.width, canvas.height);
  const at = M._malloc(image.data.length);
  M.HEAPU8.set(image.data, at);
  const answer = run(at, canvas.width, canvas.height);
  if (writeBack) {
    image.data.set(M.HEAPU8.subarray(at, at + image.data.length));
    c.putImageData(image, 0, 0);
  }
  M._free(at);
  return answer;
}

async function itemBytes(item) {
  if (item.kind === "text") return pngOf(drawText(item));
  if (!item.canvas) return item.bytes;
  if (!item.clear) return pngOf(item.canvas);
  const copy = document.createElement("canvas");
  copy.width = item.canvas.width;
  copy.height = item.canvas.height;
  copy.getContext("2d").drawImage(item.canvas, 0, 0);
  withPixels(copy, call.removeBackground, true);
  return pngOf(copy);
}

let showing = Promise.resolve(), waiting = false;
/** Sends the items to the renderer, one update at a time (fast typing shares the next one). */
function showItems() {
  if (waiting) return showing;
  waiting = true;
  showing = showing.then(async () => {
    waiting = false;
    const list = items.slice();
    const files = await Promise.all(list.map(itemBytes));
    files.forEach((bytes, i) => {
      M.FS.writeFile("/item", bytes);
      if (!call.loadItem(i, "/item")) toast(call.error());
      call.itemScale(i, list[i].scale);
    });
    call.showItems(list.length);
  }).catch((e) => { console.error(e); toast("That picture couldn't be shown."); });
  return showing;
}

async function readPicture(file) {
  const item = { kind: "image", name: file.name, scale: 1, clear: false, opaque: false };
  if (file.type === "image/gif") {
    item.bytes = new Uint8Array(await file.arrayBuffer());
    return item;
  }
  const url = URL.createObjectURL(file);
  try {
    const img = new Image();
    img.src = url;
    await img.decode();
    const w = img.naturalWidth || 1024, h = img.naturalHeight || 1024, k = Math.min(1, 1400 / Math.max(w, h));
    const canvas = item.canvas = document.createElement("canvas");
    canvas.width = Math.max(1, Math.round(w * k));
    canvas.height = Math.max(1, Math.round(h * k));
    canvas.getContext("2d", { willReadFrequently: true }).drawImage(img, 0, 0, canvas.width, canvas.height);
    item.opaque = !withPixels(canvas, call.hasTransparency);
  } finally {
    URL.revokeObjectURL(url);
  }
  return item;
}

let sampleLogo = true, sample = null;     // the Dropocalypse icon, until the visitor adds something
function addItem(item) {
  if (sampleLogo) items = [];
  sampleLogo = false;
  if (items.length < MAX_ITEMS) items.push(item);
  else items[MAX_ITEMS - 1] = item;
  set("showLogo", 1);
}
async function addPictures(files) {
  for (const file of files) {
    try {
      const item = await readPicture(file);
      addItem(item);
      if (item.opaque) toast("Is there a box around your logo? Turn on “Remove background” under Logo.");
    } catch {
      toast("Couldn't open " + file.name + " as a picture. Try a PNG, JPG, GIF, WebP or SVG.");
    }
  }
  await showItems();
  refresh("logo");
}

// ---- MilkDrop presets from the visitor ---------------------------------------------------------

async function addPresets(files) {
  const first = call.styleCount();
  for (const file of files)
    M.FS.writeFile("/user-presets/" + file.name.replace(/[^\w .,()&+'-]/g, "_"), new Uint8Array(await file.arrayBuffer()));
  call.reloadPresets();
  const added = call.styleCount() - first;
  if (added > 0) call.setStyle(first);
  toast(added > 0 ? `Added ${added} preset${added > 1 ? "s" : ""}.` : "Those presets are already in the list.");
  refresh("styles");
}

function takeFiles(files) {
  const list = [...files], milk = list.filter((f) => /\.milk$/i.test(f.name));
  const pictures = list.filter((f) => f.type.startsWith("image/"));
  const music = list.filter((f) => /^(audio|video)\//.test(f.type) || /\.(mp3|m4a|wav|flac|ogg|aac)$/i.test(f.name));
  if (milk.length) addPresets(milk);
  if (pictures.length) addPictures(pictures);
  if (music.length) start("songs", music);
  if (!milk.length && !pictures.length && !music.length && list.length) toast("Drop a picture, a song or .milk presets.");
}

// ---- Recording ---------------------------------------------------------------------------------

let recorder = null, recordTimer = 0;
const recordType = () => ["video/mp4;codecs=avc1.640028,mp4a.40.2", "video/mp4", "video/webm;codecs=vp9,opus", "video/webm"]
  .find((t) => window.MediaRecorder?.isTypeSupported(t));

function toggleRecording() {
  if (recorder) return recorder.stop();
  const type = recordType();
  if (!type || !stage.captureStream) return toast("This browser can't record. The free app for Mac, Windows and Linux can.");
  const portrait = document.body.classList.contains("portrait"), short = phone ? 720 : 1080, long = short * 16 / 9;
  recordSize = [stage.width, stage.height] = portrait ? [short, long] : [long, short];
  const stream = stage.captureStream(phone ? 30 : 60);
  if (sound.kind) for (const t of sound.out.stream.getAudioTracks()) stream.addTrack(t);
  const parts = [];
  const finish = () => {
    clearInterval(recordTimer);
    recorder = recordSize = null;
    for (const t of stream.getVideoTracks()) t.stop();
    $("record").setAttribute("aria-pressed", "false");
    $("record").lastElementChild.textContent = "Record";
  };
  try {
    recorder = new MediaRecorder(stream, { mimeType: type, videoBitsPerSecond: phone ? 8e6 : 16e6 });
  } catch {
    finish();
    return toast("This browser couldn't start recording.");
  }
  recorder.ondataavailable = (e) => { if (e.data.size) parts.push(e.data); };
  recorder.onerror = () => toast("Recording stopped because of a problem in the browser.");
  recorder.onstop = () => {
    finish();
    if (!parts.length) return toast("Nothing was recorded.");
    const d = new Date(), two = (n) => String(n).padStart(2, "0");
    const name = `Dropocalypse ${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())} ${two(d.getHours())}.${two(d.getMinutes())}.${two(d.getSeconds())}`;
    const url = URL.createObjectURL(new Blob(parts, { type }));
    const a = el("a", { href: url, download: name + (type.includes("mp4") ? ".mp4" : ".webm") });
    document.body.append(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 60000);
    toast("Saved to your downloads.");
  };
  recorder.start(1000);
  const began = Date.now();
  $("record").setAttribute("aria-pressed", "true");
  const tick = () => {
    const s = Math.floor((Date.now() - began) / 1000);
    $("record").lastElementChild.textContent = `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`;
  };
  tick();
  recordTimer = setInterval(tick, 500);
}

// ---- Panels ------------------------------------------------------------------------------------

function fader(name, format) {
  const [label, lo, hi] = SLIDERS[name];
  format ||= hi > 10 ? (v) => Math.round(v) : (v) => v.toFixed(2);
  const out = el("output", {}, format(get(name)));
  return el("label", { class: "fader" }, el("span", {}, label, out),
    el("input", { type: "range", id: "s-" + name, min: lo, max: hi, step: hi > 10 ? 1 : 0.01, value: get(name),
      oninput: (e) => { set(name, +e.target.value); out.textContent = format(+e.target.value); } }));
}
function check(label, on, change) {
  return el("label", { class: "check" }, el("input", { type: "checkbox", checked: on, onchange: (e) => change(e.target.checked) }), label);
}
const key = (label, onclick, props = {}) => el("button", { class: "key", type: "button", onclick, ...props }, label);
const resetKey = (names, id) => key("Reset these sliders", () => {
  for (const n of names) set(n, defaults[n]);
  refresh(id);
});

const thumbOf = (name) => "thumbs/" + name.toLowerCase().replace(/ /g, "-") + ".webp";
const panels = {
  styles() {
    const groups = [["Built in", []], ["MilkDrop presets", []], ["Your presets", []]];
    for (let i = 0; i < call.styleCount(); i++) groups[call.styleKind(i)][1].push(i);
    const tile = (i) => {
      const name = call.styleName(i), own = call.styleKind(i) === 2;
      return el("div", { class: "tile" },
        el("button", { type: "button", "data-style": i, onclick: () => { call.setStyle(i); } },
          own ? el("span", { class: "pic" }) : el("img", { class: "pic", src: thumbOf(name), alt: "", width: 208, height: 117 }), name),
        !own && el("input", { type: "checkbox", checked: !!call.inCycle(i), "aria-label": `Use ${name} in auto-cycle`,
          title: "Use in auto-cycle", onchange: (e) => { call.setInCycle(i, e.target.checked ? 1 : 0); saveSoon(); } }));
    };
    const out = [el("h2", {}, "Styles"), el("p", {}, "Tick the styles that Auto should switch between."),
      fader("cycleSeconds", (v) => Math.round(v) + " s")];
    for (const [title, list] of groups) if (list.length) out.push(el("h3", {}, title), el("div", { class: "tiles" }, ...list.map(tile)));
    const own = groups[2][1];
    out.push(el("h3", {}, "Add your own"));
    if (own.length) out.push(check("Use your presets in auto-cycle", !!call.inCycle(own[0]), (on) => call.setInCycle(own[0], on ? 1 : 0)));
    out.push(key("Choose .milk files", () => $("pick-milk").click()));
    return out;
  },
  music() {
    const out = [el("h2", {}, "Music"), el("p", {}, sound.kind ? "Listening to: " + sound.label : "Nothing is playing. The visuals are following a silent demo.")];
    if (sound.kind === "file") {
      const row = el("div", { class: "row" }, key(player.paused ? "Play" : "Pause", () => {
        if (player.paused) player.play(); else player.pause();
        setTimeout(() => refresh("music"), 60);
      }));
      if (songs.length > 1) row.append(key("Previous", () => playSong(song - 1)), key("Next", () => playSong(song + 1)));
      const seek = el("input", { type: "range", min: 0, max: 1000, value: 1000 * player.currentTime / (player.duration || 1),
        "aria-label": "Position in the song", oninput: (e) => { if (player.duration) player.currentTime = player.duration * e.target.value / 1000; } });
      out.push(row, seek);
    }
    const source = (kind, label) => key(label, () => start(kind), { "aria-pressed": String(sound.kind === kind) });
    out.push(el("div", { class: "stack" }, source("demo", "Demo beat"), source("file", "Play my own music"), source("mic", "Microphone or line-in"),
      canShareSound && source("tab", "A browser tab or this computer")));
    if (canShareSound) out.push(el("p", {}, "For Spotify, YouTube or DJ software: pick the tab, or your whole screen, and turn on the “share audio” switch. Chrome and Edge can do this."));
    else out.push(el("p", {}, "This device can't share another app's sound with a web page. Use the microphone or a music file."));
    if (sound.kind === "mic") {
      const pick = el("select", { "aria-label": "Microphone", onchange: (e) => start("mic", e.target.value) });
      navigator.mediaDevices.enumerateDevices().then((all) => {
        const now = sound.stream?.getAudioTracks()[0].getSettings().deviceId;
        for (const d of all) if (d.kind === "audioinput") pick.append(el("option", { value: d.deviceId, selected: d.deviceId === now }, d.label || "Microphone"));
      });
      out.push(pick);
    }
    out.push(el("h3", {}, "How it reacts"), fader("sensitivity"), fader("beatThreshold"));
    if (sound.kind) out.push(key("Stop the music", () => { stopSound(); refresh("music"); }));
    return out;
  },
  logo() {
    const out = [el("h2", {}, "Logo and text"), el("div", { class: "row" },
      key("Add a picture", () => $("pick-logo").click(), { class: "key primary" }),
      key("Add text", async () => {
        addItem({ kind: "text", name: "Text", text: "YOUR NAME", font: 1, color: 0, scale: 1 });
        await showItems();
        refresh("logo");
      }))];
    if (sampleLogo) out.push(el("p", {}, "The Dropocalypse icon is only a sample. Add yours and it takes its place. A PNG with a see-through background looks best."));
    items.forEach((item, i) => {
      if (sampleLogo) return;
      const box = el("div", { class: "item" });
      const drop = key("Remove", async () => {
        items.splice(i, 1);
        if (!items.length) {
          sampleLogo = true;
          items = [sample];
        }
        await showItems();
        refresh("logo");
      }, { "aria-label": "Remove " + item.name });
      if (item.kind === "text") {
        box.append(el("div", { class: "row" }, el("input", { type: "text", class: "grow", maxlength: 60, value: item.text, "aria-label": "Text", style: "width:auto",
          oninput: (e) => { item.text = e.target.value; showItems(); } }), drop));
        box.append(el("div", { class: "row", style: "margin-top:8px" }, ...COLORS.map(([name, color], c) => el("button", { class: "swatch", type: "button",
          "aria-label": name, "aria-pressed": String(item.color === c), onclick: () => { item.color = c; showItems(); refresh("logo"); } }, el("i", { style: "background:" + color })))));
        box.append(el("select", { "aria-label": "Font", onchange: (e) => { item.font = +e.target.value; showItems(); } },
          ...FONTS.map(([name], f) => el("option", { value: f, selected: item.font === f }, name))));
      } else {
        box.append(el("div", { class: "row" }, el("b", { class: "grow" }, item.name), drop));
        if (item.opaque) box.append(check("Remove background", item.clear, (on) => { item.clear = on; showItems(); }));
      }
      const size = el("output", {}, Math.round(item.scale * 100) + "%");
      box.append(el("label", { class: "fader" }, el("span", {}, "Size", size), el("input", { type: "range", min: 25, max: 300, value: item.scale * 100,
        oninput: (e) => { item.scale = e.target.value / 100; size.textContent = e.target.value + "%"; call.itemScale(i, item.scale); } })));
      out.push(box);
    });
    out.push(check("Show logo", !!get("showLogo"), (on) => set("showLogo", on ? 1 : 0)),
      check("Logo trails", !!get("logoTrails"), (on) => set("logoTrails", on ? 1 : 0)),
      fader("logoSize"), fader("glow"), fader("logoTint"));
    return out;
  },
  motion() {
    const moves = ["pulse", "squash", "bounce", "slide", "wobble"], layers = ["layerWave", "layerExplode", "layerBands", "layerScatter"];
    return [el("h2", {}, "Motion"), ...moves.map((n) => fader(n)), el("h3", {}, "Logo layers"),
      el("p", {}, "Makes the separate shapes or letters of your logo move on their own."), ...layers.map((n) => fader(n)), resetKey([...moves, ...layers], "motion")];
  },
  look() {
    const portrait = document.body.classList.contains("portrait");
    const shape = (label, on) => key(label, () => {
      if (recorder) return toast("Stop recording before changing the shape.");
      document.body.classList.toggle("portrait", on);
      saveSoon();
      refresh("look");
    }, { "aria-pressed": String(portrait === on) });
    return [el("h2", {}, "Look"), el("div", { class: "row" }, shape("Fill the window", false), shape("Portrait 9:16", true)),
      el("p", {}, "Recordings use the same shape. Portrait suits TikTok and Reels."), fader("beatFlash"), fader("brightness"), resetKey(["beatFlash", "brightness"], "look")];
  },
  about() {
    const link = (href, text) => el("a", { href, target: "_blank", rel: "noopener" }, text);
    const shortcuts = [["← →", "Previous / next style"], ["A", "Auto-cycle"], ["F", "Full screen"], ["T", "Show / hide the toolbar"], ["L", "Add a logo"], ["G", "Show / hide the logo"], ["R", "Record"]];
    return [el("h2", {}, "Dropocalypse in your browser"),
      el("p", {}, `The same visuals as the free app, version ${window.APP_VERSION}. The app adds listening to any program without sharing your screen, 4K recording, corner logos, a phone remote and whole folders of MilkDrop presets.`),
      el("a", { class: "key primary", href: RELEASES, target: "_blank", rel: "noopener" }, "Get the app for Mac, Windows or Linux"),
      !phone && el("h3", {}, "Keyboard"), !phone && el("div", {}, ...shortcuts.map(([k, what]) => el("p", {}, el("kbd", {}, k), " ", what))),
      el("h3", {}, "Privacy"), el("p", {}, "Your sound, pictures and recordings stay on this device. Nothing is uploaded and nothing is tracked. The page itself is hosted by GitHub."),
      el("h3", {}, "Credits"), el("p", {}, "Made by Allen Robberson. MilkDrop presets are played by projectM (LGPL-2.1). ", link("https://github.com/allenrobberson/dropocalypse", "Source code"), ", ",
        link("LICENSE.txt", "license"), ", ", link("THIRD-PARTY-NOTICES.txt", "third-party notices"), ", ", link("MilkDrop-credits.txt", "preset credits"), ".")];
  },
};

let openPanel = "";
function showPanel(id) {
  openPanel = id;
  for (const b of bar.querySelectorAll("[data-panel]")) b.setAttribute("aria-expanded", String(b.dataset.panel === id));
  panel.hidden = !id;
  if (!id) return;
  panel.replaceChildren(...panels[id]().filter(Boolean));
  panel.scrollTop = 0;
  if (!small.matches) {
    const b = bar.querySelector(`[data-panel=${id}]`).getBoundingClientRect();
    panel.style.left = Math.max(12, Math.min(b.left, innerWidth - panel.offsetWidth - 12)) + "px";
  } else panel.style.left = "";
  markStyle(true);
}
/** Redraws a panel if it's the one open, keeping its place. */
function refresh(id) {
  if (openPanel !== id) return;
  const at = panel.scrollTop;
  panel.replaceChildren(...panels[id]().filter(Boolean));
  panel.scrollTop = at;
  markStyle();
}
function markStyle(scroll) {
  if (openPanel !== "styles") return;
  for (const b of panel.querySelectorAll("[data-style]")) {
    const on = +b.dataset.style === call.style();
    if (on) b.setAttribute("aria-current", "true"); else b.removeAttribute("aria-current");
    if (on && scroll) b.scrollIntoView({ block: "center" });
  }
}

// ---- Tour ----------------------------------------------------------------------------------------
// Bubbles that point at one button after another. The page keeps working underneath, so people can
// press the button they are reading about. It starts by itself on a first visit.

const TOUR_SEEN = "dropocalypse-tour";
const tip = $("tip");
const tourButton = (id) => bar.querySelector(`[data-panel=${id}]`);
let tour = null;         // { steps, at } while it runs

function tourSeen() {
  try { return !!localStorage.getItem(TOUR_SEEN); } catch { return false; }
}
function tourSteps() {
  return [
    [tourButton("styles"), "Pick a style", `This is the style playing now. Press its name to see all ${call.styleCount()}, or use ‹ and › to flip through them.`],
    [$("auto"), "Let it change on its own", "Auto switches styles for you. In the style list you can tick the ones it may use and set how often it changes."],
    [tourButton("music"), "Choose the music", "Play your own songs or listen with the microphone. " +
      (canShareSound ? "In Chrome or Edge you can also share a tab, such as Spotify or YouTube. " : "") + "Too jumpy or too calm? Change Sensitivity here."],
    [tourButton("logo"), "Add your logo", "Put in up to 4 pictures or lines of text, and they move to the beat. You can remove a plain background here too." +
      (phone ? "" : " Dropping a picture onto the page also works.")],
    [tourButton("motion"), "Make it move your way", "Set how much your logo pulses, bounces and wobbles. Logo layers move its shapes or letters separately."],
    [tourButton("look"), "Set the shape and brightness", "Choose Portrait 9:16 for TikTok and Reels, or fill the window. Beat flash and brightness are here as well."],
    [$("record"), "Record a video", "Press once to start and again to stop. The video, with its music, is saved to your downloads."],
    [$("full"), "Fill the screen", "Good for a TV or projector." + (phone ? "" : " The F key does the same, and Esc brings you back.")],
    [$("tour"), "You're ready", `The toolbar hides while music plays. ${phone ? "Tap the screen" : "Move the mouse"} to bring it back. Press Tour to see these tips again.`],
  ].filter(([button]) => !button.hidden);
}
function showTip(at) {
  tour.at = at;
  const [button, title, text] = tour.steps[at], last = at === tour.steps.length - 1;
  showPanel("");
  for (const b of bar.querySelectorAll(".pointed")) b.classList.remove("pointed");
  button.classList.add("pointed");
  button.scrollIntoView({ block: "nearest", inline: "center" });     // phones scroll the toolbar sideways
  $("tip-title").textContent = title;
  $("tip-text").textContent = text;
  $("tip-count").textContent = `${at + 1} of ${tour.steps.length}`;
  $("tip-back").hidden = !at;
  $("tip-skip").hidden = last;
  $("tip-next").textContent = last ? "Done" : "Next";
  tip.hidden = false;
  placeTip();
  $("tip-next").focus({ preventScroll: true });
}
function startTour() {
  tour = { steps: tourSteps(), at: 0 };
  panel.classList.add("shared");
  showTip(0);
}
function endTour() {
  tour.steps[tour.at][0].classList.remove("pointed");
  tour = null;
  panel.classList.remove("shared");
  tip.hidden = true;
  try { localStorage.setItem(TOUR_SEEN, "1"); } catch { /* private window */ }
  stirred();
}
/** Keeps the bubble at its button, and clear of an open panel. Runs every frame, as the toolbar can scroll and wrap. */
function placeTip() {
  const b = tour.steps[tour.at][0].getBoundingClientRect(), w = tip.offsetWidth, h = tip.offsetHeight, gap = 14, edge = 12;
  const within = (x, most) => Math.max(edge, Math.min(x, most - edge));
  let x = within(b.left + b.width / 2 - w / 2, innerWidth - w), y, fits = true;
  const above = b.top > innerHeight / 2;
  if (openPanel) {
    const p = panel.getBoundingClientRect();
    if (small.matches) {
      y = p.top - h - gap;
      fits = y >= edge;
    } else {
      const right = p.right + gap + w + edge <= innerWidth;
      x = right ? p.right + gap : p.left - gap - w;
      y = p.top;
      fits = x >= edge;
    }
  } else y = above ? b.top - h - gap : b.bottom + gap;
  tip.classList.toggle("beside", !!openPanel);
  tip.classList.toggle("above", above);
  tip.classList.toggle("away", !fits);        // no room: the panel matters more, and the bubble returns when it closes
  tip.style.setProperty("--point", Math.max(18, Math.min(b.left + b.width / 2 - x, w - 22)) + "px");
  tip.style.transform = `translate(${Math.round(x)}px, ${Math.round(y)}px)`;
}

// ---- Toolbar, keys and dropping files ------------------------------------------------------------

let idleTimer;
/** Shows the toolbar, and hides it again after a few quiet seconds. */
function stirred() {
  document.body.classList.remove("idle");
  clearTimeout(idleTimer);
  idleTimer = setTimeout(() => {
    if (!sound.kind || openPanel || tour || bar.matches(":hover") || bar.querySelector(":focus-visible")) return stirred();
    document.body.classList.add("idle");
  }, 4000);
}
function markAuto() { $("auto").setAttribute("aria-pressed", String(!!get("autoCycle"))); }
function toggleAuto() {
  set("autoCycle", get("autoCycle") ? 0 : 1);
  markAuto();
}
function toggleFull() {
  if (document.fullscreenElement) document.exitFullscreen();
  else document.documentElement.requestFullscreen?.().catch(() => toast("Full screen isn't allowed here."));
}
function wire() {
  $("prev").onclick = () => step(-1);
  $("next").onclick = () => step(1);
  $("auto").onclick = toggleAuto;
  $("record").onclick = toggleRecording;
  $("full").onclick = toggleFull;
  $("tour").onclick = startTour;
  $("tip-next").onclick = () => { if (tour.at < tour.steps.length - 1) showTip(tour.at + 1); else endTour(); };
  $("tip-back").onclick = () => showTip(tour.at - 1);
  $("tip-skip").onclick = endTour;
  $("first").hidden = tourSeen();
  $("full").hidden = !document.documentElement.requestFullscreen;
  document.addEventListener("fullscreenchange", () => { $("full").textContent = document.fullscreenElement ? "Exit full screen" : "Full screen"; });
  for (const b of bar.querySelectorAll("[data-panel]")) b.onclick = () => showPanel(openPanel === b.dataset.panel ? "" : b.dataset.panel);
  for (const b of document.querySelectorAll("[data-source]")) b.onclick = () => start(b.dataset.source);
  document.querySelector("[data-source=tab]").hidden = !canShareSound;
  $("view").onclick = () => { if (openPanel) showPanel(""); };
  for (const type of ["pointermove", "pointerdown", "keydown"]) addEventListener(type, stirred, { passive: true });

  const pick = (id, use) => $(id).addEventListener("change", (e) => {
    const files = [...e.target.files];
    e.target.value = "";
    if (files.length) use(files);
  });
  pick("pick-logo", addPictures);
  pick("pick-music", (files) => start("songs", files));
  pick("pick-milk", addPresets);

  addEventListener("keydown", (e) => {
    if (bar.hidden || e.ctrlKey || e.metaKey || e.altKey || e.target.matches("input:not([type=checkbox]), select")) return;
    const act = { ArrowLeft: () => step(-1), ArrowRight: () => step(1), a: toggleAuto, f: toggleFull, r: toggleRecording,
      l: () => $("pick-logo").click(), g: () => { set("showLogo", get("showLogo") ? 0 : 1); refresh("logo"); },
      t: () => { showPanel(""); clearTimeout(idleTimer); document.body.classList.toggle("idle", !wasIdle); }, Escape: () => { if (openPanel || !tour) showPanel(""); else endTour(); } }[e.key.length === 1 ? e.key.toLowerCase() : e.key];
    if (act) { act(); e.preventDefault(); }
  });
  // T toggles, so it needs to know whether the toolbar was hidden before this key press woke it.
  let wasIdle = false;
  addEventListener("keydown", () => { wasIdle = document.body.classList.contains("idle"); }, { capture: true });

  let depth = 0;
  const over = (by) => { depth = Math.max(0, depth + by); $("drop").hidden = !depth; };
  addEventListener("dragenter", (e) => { e.preventDefault(); over(1); });
  addEventListener("dragleave", () => over(-1));
  addEventListener("dragover", (e) => e.preventDefault());
  addEventListener("drop", (e) => { e.preventDefault(); over(-depth); takeFiles(e.dataTransfer.files); });
  stage.addEventListener("webglcontextlost", (e) => {
    e.preventDefault();
    fail("The browser stopped the graphics. Reload the page to start again.");
  });
}

function fail(text) {
  $("start").hidden = false;
  $("choices").hidden = true;
  $("loading").hidden = false;
  $("loading").replaceChildren(text + " ", el("a", { href: RELEASES, style: "color:#ff8cc6" }, "Or get the free app."));
}

async function main() {
  if (!window.WebAssembly || !window.createDropocalypse) return fail("This browser is too old for the visuals.");
  try {
    M = await createDropocalypse({ canvas: stage, setStatus(text) {
      const m = /\((\d+)\/(\d+)\)/.exec(text);
      if (m) $("percent").textContent = Math.round(100 * m[1] / m[2]) + "%";
    } });
  } catch (e) {
    console.error(e);
    return fail("The visuals didn't load. Check your connection and reload the page.");
  }
  const n = "number", s = "string", wrap = (name, back, args = []) => M.cwrap("web_" + name, back, args);
  call = {
    init: wrap("init", n), error: wrap("error", s), frame: wrap("frame", null, [n, n]),
    audioRate: wrap("audio_rate", null, [n]), audio: wrap("audio", null, [n, n]), beats: wrap("beats", n), level: wrap("level", n),
    styleCount: wrap("style_count", n), styleName: wrap("style_name", s, [n]), styleKind: wrap("style_kind", n, [n]),
    style: wrap("style", n), setStyle: wrap("set_style", null, [n]), inCycle: wrap("in_cycle", n, [n]),
    setInCycle: wrap("set_in_cycle", null, [n, n]), reloadPresets: wrap("reload_presets", null),
    get: wrap("get", n, [s]), set: wrap("set", null, [s, n]),
    loadItem: wrap("load_item", n, [n, s]), itemScale: wrap("item_scale", null, [n, n]), showItems: wrap("show_items", null, [n]),
    removeBackground: wrap("remove_background", null, [n, n, n]), hasTransparency: wrap("has_transparency", n, [n, n, n]),
  };
  if (!call.init()) return fail(call.error());
  heap = M._malloc(HEAP_SAMPLES * 4);
  restore();
  markAuto();
  wire();
  requestAnimationFrame(frame);
  $("loading").hidden = true;
  $("choices").hidden = false;
  loadDemo().catch((e) => console.error(e));
  const icon = await fetch("icon.png");
  sample = await readPicture(new File([await icon.blob()], "Dropocalypse", { type: "image/png" }));
  if (sampleLogo) items = [sample];
  await showItems();
  window.dropocalypse = { call, sound };      // for web/tests
}
main();
}
