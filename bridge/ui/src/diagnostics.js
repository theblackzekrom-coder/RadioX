// Catches what goes wrong in the dashboard and tells the mod, so it ends up in
// radiox.log ("dashboard: ...") and in the debug bundle. Also notices when a panel
// button was pressed and nothing opened, and says so on screen.

const PANELS = {
  '.options-label': '.options-panel',
  '.rattle-toggle': '.rattle-panel',
  '.hud-toggle': '.hud-panel',
  '.safety-toggle': '.safety-panel',
};

let lastControl = '';
let lastSent = 0;
let sentRecently = 0;

function describe(el) {
  if (!el || !el.closest) return '';
  const control = el.closest('button, a, input, select, [role=button]');
  if (!control) return '';
  const name = control.getAttribute('data-key') || control.id || control.getAttribute('aria-label') ||
    (typeof control.className === 'string' ? control.className.split(/\s+/).slice(0, 2).join('.') : '') ||
    control.tagName.toLowerCase();
  return String(name).slice(0, 60);
}

export function report(kind, message, where = '') {
  const now = Date.now();
  if (now - lastSent > 60000) { lastSent = now; sentRecently = 0; }
  if (sentRecently >= 5) return;   // at most five per minute from this side
  sentRecently++;
  const body = JSON.stringify({
    kind,
    message: String(message ?? '').slice(0, 240),
    control: lastControl,
    where: String(where ?? '').replace(/^https?:\/\/[^/]*/, '').replace(/[?#].*$/, '').slice(0, 80),
  });
  fetch('/api/dashboard/error', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body })
    .catch(() => {});
}

function banner(text) {
  let el = document.querySelector('.panel-failed');
  if (!el) {
    el = document.createElement('div');
    el.className = 'panel-failed';
    el.setAttribute('role', 'alert');
    el.style.cssText = 'position:fixed;left:50%;bottom:4.5rem;transform:translateX(-50%);z-index:60;' +
      'background:#3a1d1d;color:#fff;border:1px solid #a33;border-radius:8px;padding:10px 14px;max-width:80vw;font:13px sans-serif';
    document.body.appendChild(el);
  }
  el.textContent = text;
  clearTimeout(banner.timer);
  banner.timer = setTimeout(() => el.remove(), 9000);
}

export function installDiagnostics() {
  window.addEventListener('error', (event) => {
    report('error', event.message, event.filename ? `${event.filename}:${event.lineno}` : '');
  });
  window.addEventListener('unhandledrejection', (event) => {
    const reason = event.reason;
    report('unhandledrejection', reason && reason.message ? reason.message : reason);
  });
  document.addEventListener('click', (event) => {
    lastControl = describe(event.target);
    const button = event.target && event.target.closest ? event.target.closest(Object.keys(PANELS).join(',')) : null;
    if (!button) return;
    const key = Object.keys(PANELS).find((selector) => button.matches(selector));
    const wasOpen = !!document.querySelector(PANELS[key]);   // a second click closes it
    setTimeout(() => {
      if (!wasOpen && !document.querySelector(PANELS[key])) {
        report('panel-failed', `${describe(button)} did not open ${PANELS[key]}`);
        banner('This panel failed to open. See the log, or export a debug bundle from Safety and access.');
      }
    }, 900);
  }, true);
}
