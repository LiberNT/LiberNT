/*
 * PROJECT:     LiberNT browser demo
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Boot an x86 disk image in v86, save the idle desktop and split it for the website's Try online page
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { chromium } from "playwright";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const MEMORY = 512 << 20;
const VGA_MEMORY = 16 << 20;
const CHUNK = 1 << 20;
const STATE_PART = 40 << 20;
const SETTLE_MS = 60_000;
const LIMIT_MS = +(process.env.TRY_LIMIT_MINUTES || 30) * 60_000;
const WINDOW_MS = 5_000;
const IDLE_WINDOWS = 4;
// Measured: under 10 % halted while the desktop is drawn, 68-85 % once idle, and lower on slower hosts
const IDLE_SHARE = 0.5;
const STILL_WINDOWS = 3;
const MIN_COLORS = 256;

const [image, site, build, commit, configuration] = process.argv.slice(2);
if (!image || !site || !build || !/^[0-9a-f]{11}$/.test(commit || "") || !/^(Release|Debug)$/.test(configuration || "")) {
  console.error("usage: node build.mjs IMAGE SITE BUILD COMMIT11 Release|Debug");
  process.exit(2);
}
const bios = process.env.TRY_BIOS || path.join(HERE, "bios");
const runtime = path.join(HERE, "node_modules", "v86");
const version = JSON.parse(fs.readFileSync(path.join(runtime, "package.json"), "utf8")).version.split("+")[0];
const size = fs.statSync(image).size;
if (size % CHUNK) throw new Error(`${image} is not a whole number of ${CHUNK}-byte parts`);
const logs = path.resolve(process.env.TRY_LOGS || "try-logs");
fs.mkdirSync(logs, { recursive: true });
const folder = `i386/${commit}`;
const stateFile = path.join(logs, "state.bin");

function send(res, file, req) {
  const stat = fs.statSync(file);
  const range = /^bytes=(\d+)-(\d*)$/.exec(req.headers.range || "");
  const type = file.endsWith(".js") ? "text/javascript" : file.endsWith(".wasm") ? "application/wasm" : file.endsWith(".html") ? "text/html" : "application/octet-stream";
  if (range) {
    const start = +range[1], end = range[2] ? Math.min(+range[2], stat.size - 1) : stat.size - 1;
    res.writeHead(206, { "Content-Type": type, "Content-Range": `bytes ${start}-${end}/${stat.size}`, "Content-Length": end - start + 1 });
    return fs.createReadStream(file, { start, end }).pipe(res);
  }
  res.writeHead(200, { "Content-Type": type, "Content-Length": stat.size });
  fs.createReadStream(file).pipe(res);
}

const roots = { "/v86/": path.join(runtime, "build"), "/bios/": bios, "/site/": site };
const server = http.createServer((req, res) => {
  const url = decodeURIComponent(new URL(req.url, "http://x").pathname);
  if (req.method === "POST" && url === "/state") {
    const out = fs.createWriteStream(stateFile);
    req.pipe(out);
    return out.on("finish", () => { res.writeHead(204); res.end(); });
  }
  if (url === "/" ) return send(res, path.join(HERE, "page.html"), req);
  if (url === "/disk.img") return send(res, image, req);
  const prefix = Object.keys(roots).find(item => url.startsWith(item));
  const file = prefix && path.resolve(roots[prefix], url.slice(prefix.length));
  if (!file || !file.startsWith(path.resolve(roots[prefix]) + path.sep) || !fs.existsSync(file)) {
    res.writeHead(404);
    return res.end();
  }
  send(res, file, req);
});
await new Promise(resolve => server.listen(0, "127.0.0.1", resolve));
const origin = `http://127.0.0.1:${server.address().port}`;

const browser = await chromium.launch({ channel: process.env.TRY_CHANNEL || undefined, headless: true });

async function open(name) {
  const page = await browser.newPage({ viewport: { width: 1100, height: 850 } });
  const console_log = fs.createWriteStream(path.join(logs, `${name}-console.log`));
  page.on("console", message => console_log.write(`${message.type()}: ${message.text()}\n`));
  page.on("pageerror", error => console_log.write(`pageerror: ${error.message}\n`));
  await page.goto(`${origin}/`);
  return page;
}

async function sample(page) {
  return page.evaluate(async window_ms => {
    const cpu = window.emulator.v86.cpu;
    let halted = 0, count = 0;
    const end = performance.now() + window_ms;
    while (performance.now() < end) {
      await new Promise(resolve => setTimeout(resolve, 50));
      count++;
      if (cpu.in_hlt[0]) halted++;
    }
    const canvas = document.querySelector("canvas");
    const graphical = canvas && canvas.style.display !== "none" && canvas.width >= 640;
    let hash = 0, colors = 0;
    if (graphical) {
      const data = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
      const seen = new Set();
      for (let i = 0; i < data.length; i += 4 * 7) {
        const pixel = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
        seen.add(pixel);
        hash = (Math.imul(hash, 31) + pixel) | 0;
      }
      colors = seen.size;
    }
    return { idle: halted / Math.max(1, count), graphical: !!graphical, hash, colors, width: canvas ? canvas.width : 0, height: canvas ? canvas.height : 0 };
  }, WINDOW_MS);
}

async function serial(page, name) {
  const text = await page.evaluate(() => window.serial.join(""));
  fs.writeFileSync(path.join(logs, `${name}-serial.log`), text);
}

const boot = await open("boot");
await boot.evaluate(config => window.start(config), { memory: MEMORY, vga: VGA_MEMORY, disk: { url: "/disk.img", async: true, size } });
await boot.waitForFunction(() => window.started === true, null, { timeout: 120_000 });
const started = Date.now();
const recent = [];
for (;;) {
  const found = await sample(boot);
  recent.push(found);
  const elapsed = Date.now() - started;
  console.log(`${Math.round(elapsed / 1000)} s: idle ${Math.round(found.idle * 100)} %, ${found.graphical ? `${found.width}x${found.height}, ${found.colors} colors` : "text mode"}`);
  const last = recent.slice(-Math.max(IDLE_WINDOWS, STILL_WINDOWS));
  const idle = recent.length >= IDLE_WINDOWS && recent.slice(-IDLE_WINDOWS).every(item => item.idle >= IDLE_SHARE);
  const still = recent.length >= STILL_WINDOWS && recent.slice(-STILL_WINDOWS).every(item => item.graphical && item.hash === found.hash);
  if (elapsed >= SETTLE_MS && idle && still && found.colors >= MIN_COLORS) break;
  if (elapsed > LIMIT_MS) {
    await boot.screenshot({ path: path.join(logs, "boot-timeout.png") });
    await serial(boot, "boot");
    throw new Error(`no idle desktop after ${LIMIT_MS / 60000} minutes (last: ${JSON.stringify(last.at(-1))})`);
  }
}
await boot.screenshot({ path: path.join(logs, "desktop.png") });
await serial(boot, "boot");
await boot.evaluate(async () => {
  await window.emulator.stop();
  const state = await window.emulator.save_state();
  const response = await fetch("/state", { method: "POST", body: new Blob([state]) });
  if (!response.ok) throw new Error(`state upload ${response.status}`);
});
await boot.close();
console.log(`desktop saved after ${Math.round((Date.now() - started) / 1000)} s, state ${fs.statSync(stateFile).size} bytes`);

const disk = path.join(site, folder, "disk");
const stateFolder = path.join(site, folder, "state");
fs.mkdirSync(disk, { recursive: true });
fs.mkdirSync(stateFolder, { recursive: true });
const descriptor = fs.openSync(image, "r");
const buffer = Buffer.alloc(CHUNK);
for (let offset = 0; offset < size; offset += CHUNK) {
  fs.readSync(descriptor, buffer, 0, CHUNK, offset);
  fs.writeFileSync(path.join(disk, `LiberNT-${offset}-${offset + CHUNK}.img`), buffer);
}
fs.closeSync(descriptor);
execFileSync("sh", ["-c", 'find "$0" -name "*.img" -print0 | xargs -0 -n 64 -P 4 zstd -q -15 --rm', disk], { stdio: "inherit" });
const compressed = path.join(logs, "state.bin.zst");
execFileSync("zstd", ["-q", "-f", "-19", "-T0", stateFile, "-o", compressed], { stdio: "inherit" });
const whole = fs.readFileSync(compressed);
const parts = [];
for (let offset = 0, index = 0; offset < whole.length; offset += STATE_PART, index++) {
  const name = `${folder}/state/state.bin.zst.${String(index).padStart(3, "0")}`;
  fs.writeFileSync(path.join(site, name), whole.subarray(offset, offset + STATE_PART));
  parts.push(name);
}
fs.rmSync(stateFile);
fs.rmSync(compressed);
const manifest = { v86: version, build, commit, date: new Date().toISOString().slice(0, 10), architecture: "i386", configuration, memory: MEMORY, vga_memory: VGA_MEMORY, acpi: true,
                   disk: { url: `${folder}/disk/LiberNT.img.zst`, size, chunk: CHUNK }, state: { parts, size: whole.length } };
fs.writeFileSync(path.join(site, "manifest.json"), JSON.stringify(manifest, null, 1) + "\n");

const check = await open("restore");
await check.evaluate(async config => {
  const response = await fetch("/site/manifest.json");
  const manifest = await response.json();
  const pieces = await Promise.all(manifest.state.parts.map(name => fetch(`/site/${name}`).then(item => item.arrayBuffer())));
  const whole = new Uint8Array(pieces.reduce((total, piece) => total + piece.byteLength, 0));
  let offset = 0;
  for (const piece of pieces) {
    whole.set(new Uint8Array(piece), offset);
    offset += piece.byteLength;
  }
  window.start({ ...config, memory: manifest.memory, vga: manifest.vga_memory, state: whole.buffer,
                 disk: { url: `/site/${manifest.disk.url}`, async: true, size: manifest.disk.size, use_parts: true, fixed_chunk_size: manifest.disk.chunk } });
}, {});
await check.waitForFunction(() => window.started === true, null, { timeout: 120_000 });
const restored = [];
for (let index = 0; index < 3; index++) restored.push(await sample(check));
await check.screenshot({ path: path.join(logs, "restored.png") });
await check.close();
await browser.close();
server.close();
const final = restored.at(-1);
if (!final.graphical || final.colors < MIN_COLORS || final.idle < IDLE_SHARE)
  throw new Error(`the saved desktop does not come back: ${JSON.stringify(final)}`);
console.log(`restored desktop: idle ${Math.round(final.idle * 100)} %, ${final.colors} colors; manifest ${JSON.stringify(manifest)}`);
