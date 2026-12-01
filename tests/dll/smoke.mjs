// Loads the built version.dll into a stand-in process in a temporary folder and
// checks start-up, the dashboard binding, logging and the session marker.
// Needs port 8103 free, so close the game first.
//
//   node tests/dll/smoke.mjs <output-folder>

import { spawn } from 'node:child_process';
import { copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync }
  from 'node:fs';
import { join } from 'node:path';
import { createServer } from 'node:net';
import { networkInterfaces } from 'node:os';
import { check, run, sleep, out, root, versionInfo, raw } from '../ui/harness.mjs';

const base = 'http://127.0.0.1:8103';
const portFree = () => new Promise((resolve) => {
  const server = createServer();
  server.once('error', () => resolve(false));
  server.listen(8103, '127.0.0.1', () => server.close(() => resolve(true)));
});

await run(async () => {
  if (!(await portFree())) {
    check(false, 'port 8103 is in use (close the game and run again)');
    return;
  }
  const game = join(out, 'stand-in');
  rmSync(game, { recursive: true, force: true });
  const mod = join(game, 'spotify-radio');
  mkdirSync(mod, { recursive: true });
  // The name makes the mod treat the process as the game.
  const exe = join(game, 'forzastandin.exe');
  copyFileSync(join(root, 'bridge', 'bin', 'probe', 'dll_host.exe'), exe);
  copyFileSync(join(root, 'bridge', 'bin', 'version.dll'), join(game, 'version.dll'));
  cpSync(join(root, 'bridge', 'ui', 'dist'), join(mod, 'ui', 'dist'), { recursive: true });
  cpSync(join(root, 'bridge', 'locales'), join(mod, 'locales'), { recursive: true });
  copyFileSync(join(root, 'bridge', 'data', 'cars.json'), join(mod, 'cars.json'));
  // Streamer Mode only: no player, device announcement or capture is started.
  writeFileSync(join(mod, 'options.json'),
    '{"activeSource":"vanilla","menuPlayback":"pause"}');

  const start = (seconds) => {
    const child = spawn(exe, [String(seconds)], { stdio: 'ignore', cwd: game });
    child.exited = new Promise((r) => child.on('exit', r));
    return child;
  };
  const system = async () => {
    for (let i = 0; i < 60; i++) {
      await sleep(200);
      try { return await (await fetch(base + '/api/system')).json(); } catch {}
    }
    return null;
  };
  const marker = () => readFileSync(join(mod, 'session.state'), 'utf8').trim();

  let child = start(8);
  let state = await system();
  check(state?.version === versionInfo.version, 'the DLL starts and serves its version');
  check(state?.safeMode.active === false, 'first run is not in safe mode');
  check(state?.features.every((f) => f.ok), 'no feature failed during start-up');
  check(marker() === 'running', 'session marked as running');
  const page = await raw(base + '/');
  check(page.status === 200 && page.body.includes('<div id="app">'), 'dashboard files are served');
  const lan = Object.values(networkInterfaces()).flat()
    .find((a) => a && a.family === 'IPv4' && !a.internal && !a.address.startsWith('169.254.'));
  if (lan) {
    let open = true;
    try { await raw(`http://${lan.address}:8103/`); } catch { open = false; }
    check(!open, 'not listening on the network by default');
  }
  const rattle = await (await fetch(base + '/api/rattle')).json();
  check(rattle.enabled === true && rattle.shake === false, 'first-run rattle on, shake off');
  check((await child.exited) === 0, 'the host exits normally');
  check(marker() === 'clean', 'a normal exit is marked clean');
  const log = readFileSync(join(mod, 'logs', 'spotify-radio.log'), 'utf8');
  check(log.split('\n')[0].includes(versionInfo.version) &&
    log.split('\n')[0].includes('forzastandin.exe'), 'log header names the version and process');

  child = start(60);
  state = await system();
  check(state?.safeMode.active === false, 'after a clean exit: normal start');
  child.kill();
  await child.exited;
  check(marker() === 'running', 'a killed process leaves the marker');
  child = start(6);
  state = await system();
  check(state?.safeMode.active === true && state.safeMode.reason === 'crash',
    'the next start is in safe mode');
  check(existsSync(join(mod, 'logs', 'spotify-radio.1.log')), 'the earlier log is kept');
  await child.exited;
});
