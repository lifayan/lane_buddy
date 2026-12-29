// Board / Reports / Replay tabs in one page, so the Bluetooth connection survives switching. The
// URL hash names the tab (#reports, #replay, or #csv=... which opens a recording in Replay). A
// switch fires a "tabshow" event on window with {detail: 'board' | 'reports' | 'replay'}, so
// hidden canvases redraw.

const TABS = ['board', 'reports', 'replay'];
const tab = (id) => document.getElementById(`tab-${id}`);
const panel = (id) => document.getElementById(`panel-${id}`);

export function current() {
  return TABS.find((id) => !panel(id).hidden);
}

export function show(id, { focus = false, updateHash = true } = {}) {
  for (const t of TABS) {
    const on = t === id;
    tab(t).setAttribute('aria-selected', String(on));
    tab(t).tabIndex = on ? 0 : -1;
    panel(t).hidden = !on;
  }
  if (focus) tab(id).focus();
  if (updateHash) {
    const want = id === 'board' ? '' : `#${id}`;
    if (!location.hash.startsWith('#csv=') || id === 'board') {
      history.replaceState(null, '', `${location.pathname}${want}`);
    }
  }
  window.dispatchEvent(new CustomEvent('tabshow', { detail: id }));
}

for (const id of TABS) {
  tab(id).addEventListener('click', () => show(id));
  tab(id).addEventListener('keydown', (e) => {
    if (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') return;
    e.preventDefault();
    const i = TABS.indexOf(id);
    show(TABS[(i + (e.key === 'ArrowRight' ? 1 : TABS.length - 1)) % TABS.length], { focus: true });
  });
}

const start = location.hash.startsWith('#csv=') || location.hash === '#replay' ? 'replay'
  : location.hash === '#reports' ? 'reports' : 'board';
show(start, { updateHash: false });
