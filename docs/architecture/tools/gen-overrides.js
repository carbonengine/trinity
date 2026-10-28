// (Re)generate overrides.json — the file/class → subsystem map for the shared zones (trinity/Eve, trinity/Include,
// flat trinity/*), derived from the CURRENT curated SUBSYS+MORE. Run this after you've hand-assigned new classes in a
// shared zone (i.e. edited SUBSYS/MORE) and want the classifier to learn those assignments:
//
//   node docs/architecture/tools/gen-overrides.js            # writes _overrides.json (review, then copy over overrides.json)
//   node docs/architecture/tools/gen-overrides.js --write     # overwrites overrides.json in place
//
// Directory-mapped subsystems (see subsystem-map.js dirRules) need no entry here. A class whose curated subsystem
// disagrees with its file's primary subsystem becomes a per-class override. Conflicts / not-found are reported.
'use strict';
const fs = require('fs'), path = require('path');
const lib = require('./explorer-lib');
const map = require('./subsystem-map');

const { SUBSYS, MORE } = lib.getData();
const CLEAN = new Set(map.dirRules.map(r => r.subsystem));           // subsystems resolved purely by directory
const external = new Set(map.externalSubsystems || []);

const F = lib.trackedSources().map(p => ({ p, base: path.basename(p).replace(/\.[^.]+$/, '').toLowerCase(),
  text: fs.readFileSync(path.join(lib.ROOT, p), 'utf8') }));
const baseSet = {}; F.forEach(f => { (baseSet[f.base] = baseSet[f.base] || []).push(f.p); });
function strongRe(n){ const e = lib.esc(n);
  return new RegExp('(?:\\bBLUE_(?:CLASS|INTERFACE|ABSTRACT_CLASS|ABSTRACTCLASS|TEMPLATE_CLASS|SINGLETON|STRUCT)\\(\\s*' + e + '\\s*\\))|(?:\\b(?:struct|class|union)\\s+' + e + '\\b(?:\\s+final)?\\s*(?::|\\{|$))|(?:\\benum(?:\\s+class)?\\s+' + e + '\\b\\s*(?::|\\{))', 'm'); }
function fileOf(name){ const b = name.toLowerCase();
  if (baseSet[b]) return baseSet[b].slice().sort((a, c) => a.length - c.length)[0];
  const re = strongRe(name); let best = null;
  for (const f of F){ if (!f.text.includes(name) || !re.test(f.text)) continue; if (!best || f.p.length < best.length) best = f.p; }
  return best; }
function dirSubOf(p){ for (const r of map.dirRules){ if (p.startsWith(r.prefix)) return r.subsystem; } return null; }

const classSub = {};
Object.keys(MORE).forEach(sub => MORE[sub].forEach(r => { if (!classSub[r[0]]) classSub[r[0]] = sub; }));
SUBSYS.forEach(s => (s.classes || []).forEach(c => { if (!classSub[c.n]) classSub[c.n] = s.id; }));

const byBase = {}, classOverrides = {}, notFound = [], cleanDirExceptions = [];
Object.keys(classSub).forEach(n => { const sub = classSub[n]; if (external.has(sub)) return;
  const p = fileOf(n); if (!p){ notFound.push(n); return; }
  const dsub = dirSubOf(p);
  if (dsub){ if (dsub !== sub){ classOverrides[n] = sub; cleanDirExceptions.push({ cls: n, dir: dsub, curated: sub, file: p }); } }
  else { const base = path.basename(p).replace(/\.[^.]+$/, ''); (byBase[base] = byBase[base] || []).push({ cls: n, sub }); } });

const fileOverrides = {};
Object.keys(byBase).sort().forEach(base => { const arr = byBase[base];
  const exact = arr.find(x => x.cls === base); const counts = {}; arr.forEach(x => counts[x.sub] = (counts[x.sub] || 0) + 1);
  const primary = exact ? exact.sub : Object.entries(counts).sort((a, b) => b[1] - a[1])[0][0];
  fileOverrides[base] = primary; arr.forEach(x => { if (x.sub !== primary) classOverrides[x.cls] = x.sub; }); });
// files with no curated type: hand-pinned in subsystem-map.js (a curated assignment above wins)
Object.entries(map.pinnedFiles || {}).forEach(([base, sub]) => { if (!fileOverrides[base]) fileOverrides[base] = sub; });

const sortObj = o => { const r = {}; Object.keys(o).sort().forEach(k => r[k] = o[k]); return r; };
const payload = JSON.stringify({ fileOverrides: sortObj(fileOverrides), classOverrides: sortObj(classOverrides) }, null, 1);
const dest = process.argv.includes('--write') ? path.join(__dirname, 'overrides.json') : path.join(__dirname, '_overrides.json');
fs.writeFileSync(dest, payload);
console.log(JSON.stringify({ wrote: path.relative(lib.ROOT, dest), fileOverrides: Object.keys(fileOverrides).length,
  classOverrides: Object.keys(classOverrides).length, cleanDirExceptions, notFoundCount: notFound.length,
  notFound: notFound.slice(0, 20) }, null, 1));
