// web/store.js convertPreset: argv[2] = JSON list of [hex record, target slots]; prints JSON list of hex (or "error: ...").
import { convertPreset } from '../../web/store.js';
const out = [];
for (const [hex, slots] of JSON.parse(process.argv[2])) {
  try { out.push(Buffer.from(convertPreset(new Uint8Array(Buffer.from(hex, 'hex')), slots)).toString('hex')); }
  catch (e) { out.push('error: ' + e.message); }
}
process.stdout.write(JSON.stringify(out) + '\n');
