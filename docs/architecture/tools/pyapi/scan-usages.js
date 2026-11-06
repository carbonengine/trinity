#!/usr/bin/env node
// Finds where the exposed Python API is used in one game's Python code (a synced Perforce workspace, searched locally — no
// p4 commands) and writes usages-<game>.json next to this script; scan-pyapi.js --write embeds both games into the page.
//
//   node docs/architecture/tools/pyapi/scan-usages.js <workspace root> --game=frontier|eve [--dirs=eve,carbon,packages,platformtools,evemark]
//
// Frontier: C:/Perforce/christophv-wfh_streams · EVE: C:/Perforce/christophvlad_remote/eve/branches/development/MAINLINE
//
// What counts as a usage (all by name, from the API data scan-pyapi.js --json produced next to this script):
//   classes     `trinity.<Class>` (construction, isinstance, attribute access on the module)
//   functions   `trinity.<fn>(`
//   methods     `.<method>(`  — by name only: a method name shared by several classes gets the same call sites (flagged `shared`)
//   attributes  `.<attr>` without a call, only for names that belong to exactly one class and are ≥ 6 characters (shorter or
//               shared names such as `name` / `display` would match everything)
//   helpers     `trinity.<helper>` for the Python-side helpers and singletons of packages/trinity (device, mainWindow, Load …)
// Each usage keeps the file (workspace-relative, forward slashes), the line and a short excerpt; counts are complete,
// excerpts are capped per name.
'use strict';
const fs = require('fs'), path = require('path');
const args = process.argv.slice(2); const root = args.find(a => !a.startsWith('--')); if (!root) { console.error('usage: scan-usages.js <workspace root> [--dirs a,b,c]'); process.exit(2); }
const dirsArg = (args.find(a => a.startsWith('--dirs=')) || '--dirs=eve,carbon,packages,platformtools,evemark').slice(7).split(',');
const api = JSON.parse(fs.readFileSync(path.join(__dirname, 'pyapi.json'), 'utf8'));
const GAME = (args.find(a => a.startsWith('--game=')) || '--game=frontier').slice(7);
if (!/^(frontier|eve)$/.test(GAME)){ console.error('--game must be frontier or eve'); process.exit(2); }
const OUT = path.join(__dirname, 'usages-' + GAME + '.json');
const CAP = { classes: 8, functions: 8, methods: 6, attributes: 4, helpers: 6 }, CTX = { classes: 2, functions: 3, methods: 3, attributes: 1, helpers: 3 };

// ---- name tables
const classNames = new Set(api.classes.map(c => c.name));
const fnNames = new Set(api.functions.map(f => f.name));
const methodOwners = Object.create(null); api.classes.forEach(c => c.methods.forEach(m => { (methodOwners[m.name] = methodOwners[m.name] || new Set()).add(c.name); }));
const attrOwners = Object.create(null); api.classes.forEach(c => { c.attributes.concat(c.properties).forEach(a => { (attrOwners[a.name] = attrOwners[a.name] || new Set()).add(c.name); }); });
const attrUnique = new Set(Object.keys(attrOwners).filter(n => attrOwners[n].size === 1 && n.length >= 6 && !methodOwners[n]));
const helperNames = new Set((api.helpers || []).map(h => h.name));
const PY_BUILTIN_LIKE = new Set(['Update', 'Render', 'Add', 'Remove', 'Clear', 'Get', 'Set', 'Load', 'Save', 'Reset', 'Start', 'Stop', 'Play', 'Pause', 'Create', 'Destroy', 'Initialize', 'Execute', 'Apply', 'Bind', 'Prepare', 'Release', 'Resize', 'Flush', 'Find', 'Insert', 'Append', 'Open', 'Close', 'Read', 'Write', 'Copy', 'Move', 'Run', 'Tick', 'Wait', 'Notify', 'Enable', 'Disable', 'Show', 'Hide', 'Refresh', 'Rebuild', 'Validate', 'Clone', 'Sort', 'Select', 'Delete', 'Register', 'Unregister', 'Connect', 'Disconnect', 'Attach', 'Detach', 'Map', 'Unmap', 'Lock', 'Unlock', 'Begin', 'End', 'Next', 'Previous', 'Reload', 'Unload', 'Emit', 'Fire', 'Kill']);

// ---- walk
const files = [];
function walk(d, depth){ let ents; try { ents = fs.readdirSync(d, { withFileTypes: true }); } catch (e) { return; }
  for (const e of ents){ if (e.name === '__pycache__' || e.name === 'node_modules' || e.name === '.git' || e.name === 'vendor') continue; const p = path.join(d, e.name);
    if (e.isDirectory()) walk(p, depth + 1); else if (/\.py$/i.test(e.name)) files.push(p); } }
dirsArg.forEach(d => walk(path.join(root, d), 0));
console.log('python files: ' + files.length);

// ---- scan
const hits = { classes: Object.create(null), functions: Object.create(null), methods: Object.create(null), attributes: Object.create(null), helpers: Object.create(null) };   // null-prototype: a method called 'constructor' must not hit Object.prototype
const add = (kind, name, file, line, lines) => { const h = (hits[kind][name] = hits[kind][name] || { n: 0, files: new Set(), refs: [] }); h.n++; h.files.add(file);
  if (h.refs.length < CAP[kind] && !h.refs.some(r => r.f === file)){ const c = CTX[kind]; const lo = Math.max(0, line - 1 - c), hi = Math.min(lines.length, line + c); h.refs.push({ f: file, l: line, code: lines.slice(lo, hi).map(s => s.replace(/\t/g, '    ').replace(/\s+$/, '')).join('\n'), at: line - 1 - lo }); } };
const reTri = /\btrinity\.([A-Za-z_][A-Za-z0-9_]*)\s*(\()?/g, reDot = /(?<![\w.])(?!trinity\.)[A-Za-z_][\w.\])]*\.([A-Za-z_][A-Za-z0-9_]*)\s*(\()?/g;
let tri = 0, onlyTrinityFiles = 0;
for (const f of files){ const src = fs.readFileSync(f, 'utf8'); if (!/\btrinity\b/.test(src)) continue; onlyTrinityFiles++;
  const rel = path.relative(root, f).replace(/\\/g, '/'); const lines = src.split('\n');
  lines.forEach((ln, i) => { const code = ln.replace(/#.*$/, ''); if (!code.trim()) return; let m;
    reTri.lastIndex = 0; while ((m = reTri.exec(code))){ const n = m[1]; tri++;
      if (classNames.has(n)) add('classes', n, rel, i + 1, lines); else if (fnNames.has(n) && m[2]) add('functions', n, rel, i + 1, lines); else if (helperNames.has(n)) add('helpers', n, rel, i + 1, lines); }
    reDot.lastIndex = 0; while ((m = reDot.exec(code))){ const n = m[1]; if (/^__/.test(n)) continue; if (m[2]){ if (methodOwners[n]) add('methods', n, rel, i + 1, lines); } else if (attrUnique.has(n)) add('attributes', n, rel, i + 1, lines); } });
}
const out = { game: GAME, root: root.replace(/\\/g, '/'), dirs: dirsArg, generated: new Date().toISOString().slice(0, 10), files: files.length, trinityFiles: onlyTrinityFiles };
for (const k of Object.keys(hits)){ out[k] = {}; Object.entries(hits[k]).forEach(([n, h]) => { out[k][n] = { n: h.n, files: h.files.size, refs: h.refs, shared: k === 'methods' ? methodOwners[n].size > 1 : undefined, generic: k === 'methods' ? PY_BUILTIN_LIKE.has(n) : undefined }; }); }
fs.writeFileSync(OUT, JSON.stringify(out));
const cnt = k => Object.keys(out[k]).length;
console.log(`files mentioning trinity: ${onlyTrinityFiles} · trinity.* references: ${tri} · used classes ${cnt('classes')} of ${classNames.size} · functions ${cnt('functions')} of ${fnNames.size} · method names ${cnt('methods')} of ${Object.keys(methodOwners).length} · unique attributes ${cnt('attributes')} of ${attrUnique.size} · helpers ${cnt('helpers')} of ${helperNames.size}`);
console.log('wrote ' + path.relative(process.cwd(), OUT));
