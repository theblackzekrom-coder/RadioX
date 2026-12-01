// Shared by the headless dashboard tests: starts the desktop probe with its
// scripted player, drives Edge through the DevTools protocol and counts checks.
// Nothing touches a game or a real music app.
//
//   node tests/ui/<name>.mjs <output-folder>

import { spawn, execFileSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, writeFileSync, existsSync, readFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import http from 'node:http';

export const root = join(dirname(fileURLToPath(import.meta.url)), '..', '..');
export const versionInfo = JSON.parse(readFileSync(join(root, 'version.json'), 'utf8'));
export const out = process.argv[2] ?? join(root, 'bridge', 'bin', 'probe', 'ui-test');
mkdirSync(out, { recursive: true });
export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

let passes = 0;
let failures = 0;
export function check(ok, what) {
  console.log(ok ? 'pass ' : 'FAIL ', what);
  if (ok) passes++; else failures++;
}

const running = new Set();

// port: the dashboard; keep: reuse the settings in modDir.
// source "app" runs the real "Any app" source instead of the scripted player.
export async function startProbe({ port, modDir, keep = false, seconds = 600, extra = [],
  source = 'tidal' }) {
  const exe = join(root, 'bridge', 'bin', 'probe', 'desktop_probe.exe');
  if (!existsSync(exe)) throw new Error(`build the test tools first: ${exe}`);
  const child = spawn(exe, ['--source', source, ...(source === 'tidal' ? ['--fake'] : []),
    '--serve', '--port', String(port),
    '--seconds', String(seconds), '--mod-dir', modDir, ...(keep ? ['--keep'] : []), ...extra],
    { stdio: 'ignore' });
  running.add(child);
  child.exited = new Promise((r) => child.on('exit', (code) => { running.delete(child); r(code); }));
  child.base = `http://127.0.0.1:${port}`;
  for (let i = 0; i < 60; i++) {
    await sleep(200);
    try {
      if ((await fetch(child.base + '/api/system')).ok) return child;
    } catch {}
  }
  throw new Error('the probe did not start (is the port in use?)');
}

export async function stopProbe(child) {
  child.kill();
  await child.exited;
}

// A request with any headers, including Host, which fetch does not allow.
export function raw(url, { method = 'GET', headers = {}, body } = {}) {
  return new Promise((resolve, reject) => {
    const request = http.request(url, { method, headers, agent: false, timeout: 4000 }, (res) => {
      const chunks = [];
      const done = () => resolve({ status: res.statusCode, headers: res.headers,
        body: Buffer.concat(chunks) });
      // An event stream never ends; the headers are what matters.
      if ((res.headers['content-type'] ?? '').startsWith('text/event-stream')) {
        done();
        request.destroy();
        return;
      }
      res.on('data', (c) => chunks.push(c));
      res.on('end', done);
    });
    request.on('timeout', () => request.destroy(new Error('timeout')));
    request.on('error', reject);
    if (body !== undefined) request.write(body);
    request.end();
  });
}

const edgePath = [
  'C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe',
  'C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe',
].find(existsSync);

export async function openBrowser(debugPort) {
  if (!edgePath) throw new Error('Microsoft Edge not found');
  const profile = mkdtempSync(join(out, 'edge-'));
  const edge = spawn(edgePath, ['--headless=new', `--remote-debugging-port=${debugPort}`,
    `--user-data-dir=${profile}`, '--window-size=1280,900', '--no-first-run', 'about:blank'],
    { stdio: 'ignore' });
  running.add(edge);
  let target;
  for (let i = 0; i < 75 && !target; i++) {
    await sleep(200);
    try {
      target = (await (await fetch(`http://127.0.0.1:${debugPort}/json`)).json())
        .find((t) => t.type === 'page');
    } catch {}
  }
  if (!target) throw new Error('Edge did not start');
  const ws = new WebSocket(target.webSocketDebuggerUrl);
  await new Promise((r) => (ws.onopen = r));
  let id = 0;
  const pending = new Map();
  const errors = [];
  ws.onmessage = (m) => {
    const d = JSON.parse(m.data);
    if (d.id) pending.get(d.id)(d);
    else if (d.method === 'Runtime.exceptionThrown') errors.push(d.params.exceptionDetails.text);
  };
  const cdp = (method, params = {}) => new Promise((r) => {
    pending.set(++id, r); ws.send(JSON.stringify({ id, method, params }));
  });
  await cdp('Runtime.enable');

  const page = {
    errors,
    cdp,
    async js(expression) {
      const reply = await cdp('Runtime.evaluate',
        { expression, awaitPromise: true, returnByValue: true });
      return reply.result.result?.value;
    },
    async shot(name) {
      const r = await cdp('Page.captureScreenshot', { format: 'png' });
      writeFileSync(join(out, name), Buffer.from(r.result.data, 'base64'));
    },
    desktop() {
      return cdp('Emulation.setDeviceMetricsOverride',
        { width: 1280, height: 900, deviceScaleFactor: 1, mobile: false });
    },
    async phone(width = 360, height = 640) {
      await cdp('Emulation.setDeviceMetricsOverride',
        { width, height, deviceScaleFactor: 2, mobile: true });
      await cdp('Emulation.setTouchEmulationEnabled', { enabled: true });
      await sleep(700);
    },
    async go(url, wait = 2500) {
      await cdp('Page.navigate', { url });
      await sleep(wait);
    },
    // A real click or tap in the middle of the element, so anything covering it
    // fails the test that follows.
    async tap(selector, touch = false) {
      const p = await this.js(`(() => { const r = ${selector}.getBoundingClientRect();
        return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; })()`);
      if (touch) {
        await cdp('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [p] });
        await cdp('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
      } else {
        for (const type of ['mousePressed', 'mouseReleased']) {
          await cdp('Input.dispatchMouseEvent', { type, ...p, button: 'left', clickCount: 1 });
        }
      }
      await sleep(600);
    },
    // Whether the element is on screen with nothing over its centre.
    clear(selector) {
      return this.js(`(() => { const e = ${selector}; if (!e) return false;
        const r = e.getBoundingClientRect(); const x = r.x + r.width / 2, y = r.y + r.height / 2;
        return r.width > 0 && r.left >= 0 && r.right <= innerWidth && r.top >= 0 &&
          r.bottom <= innerHeight && e.contains(document.elementFromPoint(x, y)); })()`);
    },
    // Whether every corner area of a panel is on screen and uncovered.
    fits(selector) {
      return this.js(`(() => { const p = ${selector}; if (!p) return false;
        const r = p.getBoundingClientRect();
        if (r.left < 0 || r.right > innerWidth || r.top < 0 || r.bottom > innerHeight) return false;
        return [r.left + 20, r.right - 20].every((x) => [r.top + 12, r.bottom - 12].every(
          (y) => p.contains(document.elementFromPoint(x, y)))); })()`);
    },
    async set(selector, value) {
      await this.js(`(() => { const e = ${selector}; e.value = ${JSON.stringify(value)};
        e.dispatchEvent(new Event('input', {bubbles:true}));
        e.dispatchEvent(new Event('change', {bubbles:true})); })()`);
      await sleep(500);
    },
  };
  return page;
}

export function powershell(command) {
  return execFileSync('powershell', ['-NoProfile', '-Command', command], { encoding: 'utf8' });
}

export async function run(body) {
  try {
    await body();
  } catch (error) {
    check(false, 'test crashed: ' + (error.stack ?? error));
  } finally {
    for (const child of running) child.kill();
  }
  console.log(failures ? `FAILED (${passes} passed, ${failures} failed)`
    : `ALL PASSED (${passes} passed, 0 failed)`);
  process.exit(failures ? 1 : 0);
}
