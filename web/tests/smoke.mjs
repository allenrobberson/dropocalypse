// Opens the built page in headless Chromium and checks that it really works:
//   - every style draws a picture that isn't blank and changes over time, with no WebGL errors
//   - the demo beat reaches the beat detection
//   - the first-visit tour points at each button, stays on screen and doesn't come back
//   - the panels, a logo upload, text, recording and a visitor's own preset work
//
//   web/build.sh && npm install --no-save playwright && node web/tests/smoke.mjs [screenshot-folder]
import { createServer } from "node:http";
import { readFile, writeFile, mkdir } from "node:fs/promises";
import { createRequire } from "node:module";
import path from "node:path";
import { fileURLToPath } from "node:url";

const { chromium } = createRequire(import.meta.url)("playwright");
const root = path.join(path.dirname(fileURLToPath(import.meta.url)), "../..");
const site = path.join(root, "build/web");
const shots = process.argv[2];
if (shots) await mkdir(shots, { recursive: true });

const types = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm",
  ".png": "image/png", ".webp": "image/webp", ".mp3": "audio/mpeg" };
const server = createServer(async (req, res) => {
  // Served from a sub-folder, as GitHub Pages does.
  const name = decodeURIComponent(new URL(req.url, "http://x").pathname).replace("/dropocalypse/", "/");
  try {
    const body = await readFile(path.join(site, name === "/" ? "index.html" : path.normalize(name)));
    res.writeHead(200, { "content-type": types[path.extname(name)] || (name === "/" ? "text/html" : "application/octet-stream") });
    res.end(body);
  } catch {
    res.writeHead(404).end();
  }
});
await new Promise((ok) => server.listen(0, "127.0.0.1", ok));

const problems = [];
const check = (ok, what) => { console.log((ok ? "ok    " : "FAIL  ") + what); if (!ok) problems.push(what); };

const browser = await chromium.launch({ args: ["--use-angle=swiftshader", "--enable-unsafe-swiftshader",
  "--use-fake-device-for-media-stream", "--use-fake-ui-for-media-stream", "--autoplay-policy=no-user-gesture-required"] });
const url = `http://127.0.0.1:${server.address().port}/dropocalypse/`;
async function open(viewport) {
  const page = await browser.newPage({ viewport });
  page.on("pageerror", (e) => check(false, "page error: " + e.message));
  page.on("console", (m) => { if (["error", "warning"].includes(m.type()) && !/GPU stall|swiftshader/i.test(m.text())) check(false, "console: " + m.text().slice(0, 300)); });
  page.on("requestfailed", (r) => check(false, "request failed: " + r.url()));
  page.on("response", (r) => { if (r.status() >= 400) check(false, r.status() + " " + r.url()); });

  await page.goto(url);
  await page.waitForFunction(() => window.dropocalypse?.sound.demo, null, { timeout: 90000 });
  return page;
}

// Styles, shared out over two small windows because drawing here is on the CPU. Nothing else is open
// meanwhile: a full-size window beside them can starve the rest on a build machine.
async function drawStyles(part, parts) {
  const page = await open({ width: 384, height: 216 });
  await page.click("[data-source=demo]");
  const out = await page.evaluate(async ([part, parts]) => {
    const { call } = dropocalypse, canvas = document.getElementById("stage"), gl = canvas.getContext("webgl2"), out = [];
    call.set("autoCycle", 0);
    call.set("showLogo", 0);
    const frame = () => new Promise(requestAnimationFrame);   // runs just after the page has drawn
    const grab = () => {
      const px = new Uint8Array(canvas.width * canvas.height * 4);
      gl.readPixels(0, 0, canvas.width, canvas.height, gl.RGBA, gl.UNSIGNED_BYTE, px);
      return px;
    };
    for (let i = part; i < call.styleCount(); i += parts) {
      call.setStyle(i);
      const until = performance.now() + 3600;                 // the blend from the last style takes 2.5 s
      while (performance.now() < until) await frame();
      // Beats flash some styles to one flat color for a moment, so look at five moments and keep the best.
      const best = { i, name: call.styleName(i), lit: 0, changed: 0, colors: 0, shot: "" };
      let a = grab();
      for (let look = 0; look < 5; look++) {
        for (let f = 0; f < 6; f++) await frame();
        const b = grab(), n = b.length / 4, colors = new Set();
        let lit = 0, changed = 0;
        for (let p = 0; p < b.length; p += 4) {
          if (b[p] + b[p + 1] + b[p + 2] > 24) lit++;
          if (Math.abs(a[p] - b[p]) + Math.abs(a[p + 1] - b[p + 1]) + Math.abs(a[p + 2] - b[p + 2]) > 12) changed++;
          colors.add((b[p] >> 4) << 8 | (b[p + 1] >> 4) << 4 | b[p + 2] >> 4);
        }
        if (colors.size > best.colors) best.shot = canvas.toDataURL("image/jpeg", 0.85);
        best.lit = Math.max(best.lit, lit / n);
        best.changed = Math.max(best.changed, changed / n);
        best.colors = Math.max(best.colors, colors.size);
        a = b;
      }
      out.push({ ...best, error: gl.getError() });
    }
    return out;
  }, [part, parts]);
  await page.close();
  return out;
}
const result = (await Promise.all([0, 1].map((part) => drawStyles(part, 2)))).flat().sort((a, b) => a.i - b.i);
check(result.length === 41, `41 styles (found ${result.length})`);
// Kaleido Bloom shrinks to a small flower in the middle for a few seconds at a time.
for (const s of result)
  check(s.lit > (s.name === "Kaleido Bloom" ? 0.001 : 0.02) && s.changed > (s.name === "Kaleido Bloom" ? 0.0005 : 0.01) && s.colors > 3 && s.error === 0,
    `${s.name}: ${(s.lit * 100).toFixed(1)}% lit, ${(s.changed * 100).toFixed(1)}% moving, ${s.colors} colors, WebGL error ${s.error}`);
if (shots) {
  await mkdir(path.join(shots, "styles"), { recursive: true });
  for (const s of result) await writeFile(path.join(shots, "styles", s.name.toLowerCase().replaceAll(" ", "-") + ".jpg"), Buffer.from(s.shot.split(",")[1], "base64"));
  const sheet = await browser.newPage({ viewport: { width: 1320, height: 1250 } });
  await sheet.setContent("<body style='margin:8px;background:#222;color:#fff;font:12px sans-serif;display:grid;grid-template-columns:repeat(7,1fr);gap:6px'>" +
    result.map((s) => `<div><img src="${s.shot}" style="width:100%"><br>${s.name}</div>`).join(""));
  await sheet.screenshot({ path: path.join(shots, "styles.png") });
  await sheet.close();
}

const page = await open({ width: 1280, height: 720 });
check(true, "the page loads");
if (shots) await page.screenshot({ path: path.join(shots, "start.png") });

await page.click("[data-source=demo]");
await page.waitForTimeout(2500);
check(await page.evaluate(() => dropocalypse.call.beats()) > 2, "the demo beat is heard");

// The tour. Used on a computer and a phone-sized screen.
async function takeTour(name) {
  const steps = +(await page.locator("#tip-count").textContent()).split(" of ")[1];
  let good = 0;
  for (let i = 0; i < steps; i++) {
    await page.waitForTimeout(150);
    const fits = await page.evaluate(() => {
      const t = document.getElementById("tip").getBoundingClientRect(), b = document.querySelector("#bar .pointed").getBoundingClientRect();
      const a = document.querySelector("#tip .arrow").getBoundingClientRect(), x = a.left + a.width / 2;
      const inside = (r) => r.left >= 0 && r.top >= 0 && r.right <= innerWidth && r.bottom <= innerHeight;
      return inside(t) && inside(b) && (t.top >= b.bottom || t.bottom <= b.top) && x >= b.left && x <= b.right;
    });
    if (fits) good++;
    if (shots) await page.screenshot({ path: path.join(shots, `${name}-${i + 1}.png`) });
    if (i === 2) {
      await page.click("#bar [data-panel=music]");
      await page.waitForTimeout(150);
      if (shots) await page.screenshot({ path: path.join(shots, `${name}-panel.png`) });
      check(await page.evaluate(() => {
        const t = document.getElementById("tip").getBoundingClientRect(), p = document.getElementById("panel").getBoundingClientRect();
        return !document.getElementById("tip").classList.contains("away") && (t.right <= p.left || t.left >= p.right || t.bottom <= p.top);
      }), `${name}: the bubble stays clear of an open panel`);
    }
    await page.click("#tip-next");
  }
  check(steps === 9 && good === steps, `${name}: ${good} of ${steps} bubbles point at their button`);
  check(await page.locator("#tip").isHidden() && await page.locator("#bar .pointed").count() === 0, `${name}: closes at the end`);
}
check(await page.locator("#tip").isVisible(), "the tour starts on a first visit");
await takeTour("tour");

// Panels.
await page.mouse.move(300, 300);
await page.evaluate(() => dropocalypse.call.setStyle(24));
for (const id of ["styles", "music", "motion", "look", "about", "logo"]) {
  await page.click(`#bar [data-panel=${id}]`);
  check(await page.locator("#panel h2").isVisible(), id + " panel opens");
  if (shots) await page.screenshot({ path: path.join(shots, `panel-${id}.png`) });
}

// Logos.
await page.setInputFiles("#pick-logo", path.join(root, "docs/app-store/screenshots/Dropocalypse-5-plasma.jpg"));
await page.getByText("Remove background", { exact: true }).click();
await page.getByRole("button", { name: "Add text" }).click();
await page.locator("#panel input[type=text]").fill("DJ TEST");
check(await page.locator("#panel .item").count() === 2, "a picture and a text item are added");
await page.waitForTimeout(800);
if (shots) await page.screenshot({ path: path.join(shots, "logos.png") });

// The visitor's own preset and song.
await page.setInputFiles("#pick-milk", { name: "My preset.milk", mimeType: "text/plain", buffer: await readFile(path.join(root, "milkdrop/presets/05 Dark Galaxy.milk")) });
await page.waitForFunction(() => dropocalypse.call.styleCount() === 42);
check(await page.evaluate(() => dropocalypse.call.styleName(dropocalypse.call.style())) === "My preset", "a visitor's own preset plays");
await page.setInputFiles("#pick-music", path.join(site, "demo.mp3"));
await page.waitForFunction(() => dropocalypse.sound.kind === "file");
const heard = await page.evaluate(() => dropocalypse.call.beats());
await page.waitForTimeout(2500);
check(await page.evaluate(() => dropocalypse.call.beats()) > heard, "a visitor's own song is heard");

// Microphone (Chromium's stand-in beeps).
await page.click("#bar [data-panel=music]");
await page.getByRole("button", { name: "Microphone or line-in" }).click();
await page.waitForFunction(() => dropocalypse.sound.kind === "mic");
check(true, "the microphone opens");

// Recording.
await page.mouse.move(310, 300);
await page.click("#record");
await page.waitForTimeout(2500);
const [download] = await Promise.all([page.waitForEvent("download"), page.click("#record")]);
const size = (await readFile(await download.path())).length;
check(size > 20000, `a recording is saved (${download.suggestedFilename()}, ${Math.round(size / 1024)} KB)`);
if (shots) await download.saveAs(path.join(shots, "recording" + path.extname(download.suggestedFilename())));

// Settings come back, and a phone-sized screen fits.
await page.evaluate(() => { document.getElementById("auto").click(); });
const auto = await page.evaluate(() => dropocalypse.call.get("autoCycle"));
await page.waitForTimeout(600);
await page.setViewportSize({ width: 390, height: 780 });
await page.reload();
await page.waitForFunction(() => window.dropocalypse?.sound.demo);
check(await page.evaluate(() => dropocalypse.call.get("autoCycle")) === auto, "settings are remembered");
if (shots) await page.screenshot({ path: path.join(shots, "phone-start.png") });
await page.click("[data-source=demo]");
check(await page.locator("#tip").isHidden(), "the tour doesn't come back");
await page.click("#tour");
await takeTour("phone-tour");
await page.click("#tour");
await page.click("#tip-skip");
check(await page.locator("#tip").isHidden(), "the tour can be skipped");
await page.click("#bar [data-panel=styles]");
await page.waitForTimeout(800);
if (shots) await page.screenshot({ path: path.join(shots, "phone.png") });
check(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), "nothing is wider than a phone screen");

await browser.close();
server.close();
console.log(problems.length ? `\n${problems.length} problem(s)` : "\nAll good");
process.exit(problems.length ? 1 : 0);
