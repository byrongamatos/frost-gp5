// The diagnostic report: what the website and the pedal can tell about a problem, shown to the player to copy into a
// GitHub issue (nothing leaves the page by itself). No personal data beyond the browser version: the site and browser, the pedal's
// firmware, status, chain and the last MIDI messages it received (7E 22: what a controller on its USB HOST port really
// sends), the controller's setup, the looper's mode and the errors this page met.

const MAX_ERRORS = 30, errors = [];
/** Keep the page's errors from the start, for the report (message and where only). */
export function startDiagnostics() {
  const keep = text => { errors.push({ at: new Date().toISOString(), text: String(text).slice(0, 400) }); if (errors.length > MAX_ERRORS) errors.shift(); };
  addEventListener('error', e => keep(`${e.message} @ ${(e.filename || '').split('/').pop()}:${e.lineno}`));
  addEventListener('unhandledrejection', e => keep(`unhandled: ${e.reason?.message || e.reason}`));
  const original = console.error.bind(console);
  console.error = (...a) => { keep(a.map(x => x?.message || x).join(' ')); original(...a); };
}

const hex = bytes => Array.from(bytes || [], b => b.toString(16).padStart(2, '0')).join(' ');
const NOTE = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
/** A USB-MIDI packet (cable/CIN, status, data) in words. */
export function midiText(p) {
  const [h, s, d1, d2] = p, cable = h >> 4, ch = (s & 15) + 1, kind = s & 0xf0;
  const where = cable ? ` (cable ${cable})` : '';
  if (s >= 0xf0) return (s === 0xf0 || (h & 15) <= 7 ? 'SysEx' : `system ${s.toString(16)}`) + where;
  if (kind === 0xc0) return `PC ${d1} ch${ch}` + (ch === 1 ? ` (preset ${String(d1 + 1).padStart(2, '0')})` : '') + where;
  if (kind === 0xb0) return `CC ${d1} = ${d2} ch${ch}` + where;
  if (kind === 0x90) return `note on ${NOTE[d1 % 12]}${Math.floor(d1 / 12) - 1} ${d2} ch${ch}` + where;
  if (kind === 0x80) return `note off ${NOTE[d1 % 12]}${Math.floor(d1 / 12) - 1} ch${ch}` + where;
  return `${hex(p)}${where}`;
}
const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;

/** Everything the pedal can tell, each part on its own: a part that fails is noted and the rest still comes. */
async function pedalPart(pedal) {
  const ask = async (q, ms = 1500) => { try { return await pedal.ask(new Uint8Array(q), ms); } catch (e) { return { error: e.message || String(e) }; } };
  const out = {};
  const id = await ask([0x7e, 0x1e]);
  out.firmware = id?.length > 3 ? new TextDecoder().decode(id.slice(3)).replace(/\0.*$/, '') : id;
  const st = await ask([0x7e, 0x1c]);
  out.status = st?.length >= 10 ? { preset: st[3] + 1, pending: st[4] === 255 ? null : st[4] + 1, busy: !!st[5], error: st[6], bypass: !!st[7], volume: st[8], ready: !!st[9] } : st;
  const c = await ask([0x7e, 0x18]);
  const cn = c?.length >= 37 && (c.length - 10) % 3 === 0 ? (c.length - 10) / 3 : 6, ca = 3 + 3 * cn;   // 9-slot replies: 3N+10 bytes
  out.chain = c?.length >= 28 ? { types: Array.from(c.slice(3, 3 + cn)), order: Array.from(c.slice(3 + cn, 3 + 2 * cn)), enabled: Array.from(c.slice(3 + 2 * cn, 3 + 3 * cn)), refused: c[ca + 5], why: c[ca + 6] } : c;
  // The MIDI log, 8 messages a request, oldest first. 7E 22 i w: w 0 the live log, 1 the
  // copy the pedal kept when this website connected, i.e. what came before it (a controller on the USB HOST port),
  // which the website's own traffic cannot push out.
  const readLog = async which => {
    const log = { entries: [] }, head = 23;
    for (let first = 0; first < 64;) {
      const r = await ask([0x7e, 0x22, first, which]);
      if (!(r?.length >= head) || r[2] !== 1) { if (!first) log.unsupported = r?.error || 'no answer'; break; }
      log.total = u32(r, 3); log.clock = u32(r, 7); log.kept = r[11]; log.sysex = u32(r, 15); log.copiedAt = u32(r, 19);
      const n = r[13];
      for (let k = 0; k < n; k++) {
        const o = head + 8 * k, ms = u32(r, o), p = Array.from(r.slice(o + 4, o + 8));
        log.entries.push({ ms: ms & 0x7fffffff, self: ms >>> 31 === 1, bytes: hex(p), text: midiText(p) });
      }
      first += n; if (!n || first >= log.kept) break;
    }
    return log;
  };
  out.midi = await readLog(0);
  if (out.midi.unsupported) out.midi.unsupported = 'this firmware has no MIDI log';
  else if (out.midi.copiedAt) {
    out.midiBeforeSite = await readLog(1);
    out.midiBeforeSite.note = 'what reached the pedal before this website connected (kept by the pedal at that moment)';
  }
  const media = await ask([0x7e, 0x21]);   // the 2-byte form only reads
  out.media = media?.length ? hex(media) : media;
  return out;
}

/** The report; hooks give what the page knows: pedal() the connected pedal or null, mode(), controller(), looper(). */
export async function collect(hooks, note = '') {
  const report = {
    format: 'frost-diagnostic', version: 1, at: new Date().toISOString(), note: String(note).slice(0, 2000),
    site: { version: new URL(import.meta.url).searchParams.get('v'), origin: location.origin, page: location.hash, lang: document.documentElement.lang,
      skin: document.documentElement.dataset.skin || null, browser: navigator.userAgent, midi: !!navigator.requestMIDIAccess },
    connection: hooks.mode?.() || 'off',
  };
  const pedal = hooks.pedal?.();
  report.pedal = pedal ? await pedalPart(pedal) : { connected: false };
  try { report.controller = hooks.controller?.() ?? null; } catch (e) { report.controller = { error: e.message }; }
  try { report.looper = hooks.looper?.() ?? null; } catch (e) { report.looper = { error: e.message }; }
  report.errors = errors.slice();
  return report;
}

/** The dialog: a note, the report to read, Copy and a link to a new GitHub issue. */
export function openDiagnostic(hooks, toast) {
  let dlg = document.getElementById('diag-dialog');
  if (!dlg) {
    dlg = document.createElement('dialog'); dlg.id = 'diag-dialog'; dlg.className = 'diagdialog';
    dlg.innerHTML = `<form method="dialog" class="diagform">
      <h2>Diagnostic report</h2>
      <p class="hint">Say what happened and what you expected. Keep the pedal connected by USB and on: it remembers the last MIDI messages it received (also from a controller on its USB HOST port) until it is switched off. Nothing leaves this page: copy the report and paste it into a new issue on GitHub.</p>
      <label><span class="inputlabel">What happened</span><textarea data-role="note" rows="3" maxlength="2000"></textarea></label>
      <span class="micro">e.g. with the Chocolate on H, every press goes back to preset 01</span>
      <div class="diagrow"><button type="button" class="btn ghost small" data-role="read">Read the pedal again</button><span class="micro" data-role="state"></span></div>
      <pre class="diagtext" data-role="text" data-i18n-skip></pre>
      <div class="diagrow"><button type="button" class="btn primary" data-role="copy">Copy</button><a class="btn ghost" href="https://github.com/freelender/frost-gp5/issues/new" target="_blank" rel="noopener">Open a GitHub issue</a><button class="btn ghost" value="close">Close</button></div>
    </form>`;
    document.body.append(dlg);
  }
  const q = r => dlg.querySelector(`[data-role="${r}"]`);
  let report = null;
  // One read at a time: pedal.ask matches replies by their first two bytes, so two reads at once could swap 7E 22 replies.
  const read = async () => {
    if (q('read').disabled) return;
    q('state').textContent = 'Reading the pedal…'; q('copy').disabled = true; q('read').disabled = true;
    try {
      report = await collect(hooks, q('note').value);
      q('text').textContent = JSON.stringify(report, null, 2);
      q('state').textContent = report.pedal.connected === false ? 'No pedal connected: only the website part is in the report.' : `${report.pedal.midi?.entries?.length || 0} MIDI messages from the pedal.`;
      q('copy').disabled = false;
    } finally { q('read').disabled = false; }
  };
  q('read').onclick = read;
  q('note').oninput = () => { if (report) { report.note = q('note').value.slice(0, 2000); q('text').textContent = JSON.stringify(report, null, 2); } };
  q('copy').onclick = async () => { try { await navigator.clipboard.writeText(q('text').textContent); toast?.('Copied.', 'ok'); } catch { toast?.('Could not copy: select the text and copy it.', 'bad'); } };
  q('text').textContent = '';
  dlg.showModal(); read();
}
