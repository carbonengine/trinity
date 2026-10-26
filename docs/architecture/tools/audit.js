// Audit the architecture explorer's curated data against the CURRENT trinity source, and report drift so a maintainer
// knows exactly what to update after code changes. Read-only: prints a report, writes candidate lists to _audit-*.txt.
//
//   node docs/architecture/tools/audit.js
//
// Sections:
//   1. Renamed / removed classes   – curated nodes no longer defined in source (were present before)
//   2. Unclassifiable source files – new files in a shared zone the classifier doesn't cover (add to overrides.json)
//   3. Dead / moved DECL_FILE map  – declaring-file overrides that no longer hold (regenerate with build-declmap.js)
//   4. Stale inheritance (bases)   – MORE rows whose bases differ from source
//   5. Dangling edges              – SUBSYS edges/deps pointing at names that exist nowhere
//   6. New candidate classes       – source types not yet shown (MORE is a curated subset, so this is informational)
'use strict';
const fs = require('fs'), path = require('path');
const lib = require('./explorer-lib');
const map = require('./subsystem-map');

const { SUBSYS, MORE, DECL_FILE } = lib.getData();
const classify = lib.makeClassifier(map);
const decls = lib.scanDecls(map.defMacros);

const defined = new Set(decls.map(d => d.name));
lib.scanNamespaces().forEach(n => defined.add(n));   // curated "namespace" rows (PostProcessBlur, Tr2RenderContextEnum…)
const declsByName = {}; decls.forEach(d => { (declsByName[d.name] = declsByName[d.name] || []).push(d); });
const ownFile = new Set(lib.trackedSources().map(p => path.basename(p).replace(/\.[^.]+$/, '').toLowerCase()));
const resolvable = n => defined.has(n) || ownFile.has(n.toLowerCase());

// curated node names → subsystem (MORE + SUBSYS key classes); plus every referenced name (bases/holds/edges)
const nodeSub = {};              // real nodes shown in the map
const allNames = new Set();      // every name the data references at all
MORE && Object.keys(MORE).forEach(sub => MORE[sub].forEach(r => { nodeSub[r[0]] = nodeSub[r[0]] || sub; allNames.add(r[0]);
  String(r[2] || '').split(',').map(s => s.trim()).filter(Boolean).forEach(b => allNames.add(b)); }));
SUBSYS.forEach(s => (s.classes || []).forEach(c => { nodeSub[c.n] = nodeSub[c.n] || s.id; allNames.add(c.n);
  (c.b || []).forEach(b => allNames.add(b)); (c.h || []).forEach(h => allNames.add(h)); }));
SUBSYS.forEach(s => (s.edges || []).forEach(e => { allNames.add(e[0]); allNames.add(e[1]); }));

const externalSubs = new Set(map.externalSubsystems || []);
const externalTypes = new Set(map.externalTypes || []);
const isExternal = n => externalTypes.has(n) || /[^A-Za-z0-9_]/.test(n);   // allowlisted, or nested/templated (::,<>)
const nl = a => a.length ? a.join('\n  ') : '(none)';
const cap = (a, n) => a.length > n ? a.slice(0, n).concat(['… +' + (a.length - n) + ' more']) : a;

// ---- 1. renamed / removed: curated nodes not resolvable in source and not a known-external type ----
const removed = [];
let externalCount = 0;
Object.keys(nodeSub).forEach(n => {
  if (externalSubs.has(nodeSub[n]) || resolvable(n)) return;
  if (isExternal(n)) { externalCount++; return; }
  removed.push(n + '  [' + nodeSub[n] + ']');
});

// ---- 2. unclassifiable NEW source files in a shared zone (Eve / Include / flat trinity) ----
const sharedZone = f => /^trinity\/Eve\//.test(f) || /^trinity\/Include\//.test(f) || /^trinity\/[^/]+\.[^/]+$/.test(f);
const unclassifiable = [];
const seenUncl = new Set();
decls.forEach(d => { if (classify(d.name, d.file) === null && sharedZone(d.file) && !seenUncl.has(d.file)){
  seenUncl.add(d.file); unclassifiable.push(d.name + '  (' + d.file + ')'); } });

// ---- 3. dead / moved DECL_FILE entries ----
const declBases = {}; decls.forEach(d => { (declBases[d.name] = declBases[d.name] || new Set()).add(path.basename(d.file).replace(/\.[^.]+$/, '')); });
const declDead = [], declMoved = [];
Object.keys(DECL_FILE).forEach(n => { const want = DECL_FILE[n];
  if (!declBases[n]) { if (!ownFile.has(n.toLowerCase())) declDead.push(n + ' → ' + want + '  (no definition found)'); return; }
  if (!declBases[n].has(want)) declMoved.push(n + ': map says ' + want + ', now in ' + [...declBases[n]].join('/')); });

// ---- 4. renamed/removed BASE types: bases the data lists that no longer resolve to a source type ----
const baseRefs = new Set();
MORE && Object.keys(MORE).forEach(sub => MORE[sub].forEach(r => String(r[2] || '').split(',').map(s => s.trim()).filter(Boolean).forEach(b => baseRefs.add(b))));
SUBSYS.forEach(s => (s.classes || []).forEach(c => { (c.b || []).forEach(b => baseRefs.add(b)); (c.h || []).forEach(h => baseRefs.add(h)); }));
const removedBases = [];
baseRefs.forEach(b => { if (resolvable(b) || (nodeSub[b] && externalSubs.has(nodeSub[b])) || isExternal(b)) return;
  removedBases.push(b); });                                  // referenced base no longer resolves & not known-external

// ---- 5. dangling edges ----
const dangling = [];
SUBSYS.forEach(s => (s.edges || []).forEach(e => { [e[0], e[1]].forEach(x => {
  // an edge endpoint that no longer resolves and isn't a known-external type → the class was removed/renamed.
  if (!resolvable(x) && !isExternal(x) && !(nodeSub[x] && externalSubs.has(nodeSub[x])))
    dangling.push(s.id + ': ' + e[0] + ' → ' + e[1] + '  (' + x + ' unresolved)'); }); }));

// ---- 6. new candidate classes per subsystem (informational; MORE is a curated subset) ----
const moreNames = {}; MORE && Object.keys(MORE).forEach(sub => moreNames[sub] = new Set(MORE[sub].map(r => r[0])));
const candidates = {};
decls.forEach(d => { const sub = classify(d.name, d.file); if (!sub) return;
  if ((moreNames[sub] && moreNames[sub].has(d.name)) || nodeSub[d.name]) return;
  (candidates[sub] = candidates[sub] || []).push(d.name); });
const candLines = Object.keys(candidates).sort().map(s => s + ': ' + candidates[s].length);
fs.writeFileSync(path.join(__dirname, '_audit-candidates.txt'),
  Object.keys(candidates).sort().map(s => '## ' + s + ' (' + candidates[s].length + ')\n' + candidates[s].sort().join('\n')).join('\n\n') + '\n');
if (unclassifiable.length) fs.writeFileSync(path.join(__dirname, '_audit-unclassified.txt'), unclassifiable.join('\n') + '\n');

console.log(`Trinity architecture-explorer audit  (source: ${lib.trackedSources().length} tracked files, ${decls.length} type defs)\n`);
console.log(`1. RENAMED / REMOVED — curated nodes no longer defined in source (ACTION: rename or drop in SUBSYS/MORE):\n  ${nl(cap(removed, 40))}\n`);
console.log(`2. UNCOVERED shared-zone types — in trinity/Eve|Include|flat but not classifiable; regen-more would omit them.\n   (Mostly intentionally-uncurated helpers. Add to overrides.json only to show one, or when a NEW file appears here):\n  ${nl(cap(unclassifiable, 40))}\n`);
console.log(`3a. DEAD DECL_FILE entries — declaring type not found (ACTION: rerun build-declmap.js):\n  ${nl(cap(declDead, 40))}\n`);
console.log(`3b. MOVED DECL_FILE entries — type now declared elsewhere (ACTION: rerun build-declmap.js):\n  ${nl(cap(declMoved, 40))}\n`);
console.log(`4. RENAMED / REMOVED base types — a base listed in the data no longer resolves (ACTION: fix the base name):\n  ${nl(cap(removedBases, 40))}\n`);
console.log(`5. DANGLING edges — SUBSYS edge/dep endpoint exists nowhere (ACTION: fix or remove edge):\n  ${nl(cap(dangling, 40))}\n`);
console.log(`6. NEW candidate classes per subsystem (source types not shown; MORE is curated, so review only — full list in _audit-candidates.txt):\n  ${nl(candLines)}\n`);
console.log(`(informational) curated nodes on the known-external allowlist (vcpkg/Blue/shader/nested) — not actionable: ${externalCount}`);
