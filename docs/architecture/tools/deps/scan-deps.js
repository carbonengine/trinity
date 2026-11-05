#!/usr/bin/env node
// Measures the include graph between Trinity's subsystems and (with --write) splices it into the dependency map
// (docs/architecture/trinity-dependency-map.html, `const DEPS = {...}`).
//
//   node docs/architecture/tools/deps/scan-deps.js            # print a summary (--json also writes deps.json next to this script)
//   node docs/architecture/tools/deps/scan-deps.js --write    # also splice the data into the HTML
//
// Every git-tracked C++ source (tests excluded, same set the explorers' code viewer fetches) is classified into a
// subsystem by the architecture explorer's classifier (tools/subsystem-map.js + overrides.json), its `#include` lines
// are resolved against the tracked files, and each include whose two ends sit in different subsystems counts one
// dependency includer-subsystem → included-subsystem. Includes that resolve to no tracked file are bucketed by their
// first path segment (vendor / Blue / system headers) and reported, not drawn.
'use strict';
const fs = require('fs'), path = require('path');
const lib = require('../explorer-lib');
const map = require('../subsystem-map');
const ROOT = lib.ROOT;
const OUT_JSON = path.join(__dirname, 'deps.json');   // written only with --json (the HTML carries the data; the json is a by-product for scripts)
const HTML = path.join(ROOT, 'docs/architecture/trinity-dependency-map.html');
const WRITE = process.argv.includes('--write');

const data = lib.getData();                        // SUBSYS / LAYERS from the architecture explorer (ids, labels, layers, purposes, curated deps)
const layerOrder = Object.keys(data.LAYERS);       // found, asset, render, anim, scene (bottom → top)
const subs = data.SUBSYS.map(s => ({ id: s.id, label: s.label, layer: s.layer, purpose: s.purpose || '', curated: (s.deps || []).map(d => ({ to: d[0], reason: d[1] })) }));
const subById = {}; subs.forEach(s => subById[s.id] = s);
const classifyRaw = lib.makeClassifier(map);
// a Python binding shim (X_Blue.cpp / X_Blue2.cpp) belongs to the subsystem of the class it binds
function classify(file){ return classifyRaw('', file) || classifyRaw('', file.replace(/_Blue2?\.(cpp|h)$/i, '.$1')); }
const files = lib.trackedSources();
// Blue framework headers come from vcpkg (not tracked); an include of one counts as a dependency on the Blue pseudo-subsystem
const BLUE_INC = /^(I?Blue[A-Z][A-Za-z0-9]*|ICacheable|IRoot|IInitialize|INotify|IListNotify|ITriObserverLocal|ISimTimeRebaseNotify|ICustomPersist)\.h$/;

// --- index tracked files for include resolution
const byBase = {};                                  // basename → [paths]
files.forEach(f => { const b = path.basename(f).toLowerCase(); (byBase[b] = byBase[b] || []).push(f); });
const fileSet = new Set(files);
function resolveInclude(inc, fromFile){
  const norm = inc.replace(/\\/g, '/');
  const base = path.basename(norm).toLowerCase();
  const cands = byBase[base]; if (!cands) return null;
  // 1) a candidate whose path ends with the include string (handles "Eve/Turret/EveTurretSet.h")
  const suffix = cands.filter(c => c.toLowerCase().endsWith('/' + norm.toLowerCase()) || c.toLowerCase() === norm.toLowerCase());
  if (suffix.length === 1) return suffix[0];
  // 2) relative to the includer's directory
  const rel = path.posix.normalize(path.posix.join(path.posix.dirname(fromFile), norm));
  if (fileSet.has(rel)) return rel;
  // 3) same subsystem root as the includer (trinity/<X>/ … ), then any unique candidate
  const pool = suffix.length ? suffix : cands;
  if (pool.length === 1) return pool[0];
  const fromSub = classify(fromFile);
  const same = pool.filter(c => classify(c) === fromSub);
  if (same.length === 1) return same[0];
  return { ambiguous: pool };
}

// --- type names defined in tracked source (one subsystem each) + the Blue framework types the explorer catalogues:
//     the second measure counts references to these names from files of OTHER subsystems (sees through the precompiled header)
function blank(src){ return src.replace(/\/\*[\s\S]*?\*\//g, m => m.replace(/[^\n]/g, ' ')).replace(/\/\/[^\n]*/g, m => ' '.repeat(m.length)).replace(/"(?:\\.|[^"\\\n])*"/g, m => ' '.repeat(m.length)); }
//     A name defined in more than one subsystem, or a generic nested-struct name (`Type`, `Entry`, `Attribute` …), is skipped as
//     noise; ShaderCompiler's own types (its Vector4 shadows the vcpkg math type) count only from subsystems that include one of its headers.
const GENERIC = new Set(['Attribute','Entry','Node','Result','Type','Data','State','Item','Value','Point','Handle','Options','Config','Context','Buffer','Texture','Sampler','Variable','Parameter','Element','Info','Desc','Header','Record','Slot','Range','Frame','Pass','Stage','Layer','Group','List','Pool','Chunk','Block','Flags','Mode','Kind','Format','Usage','Vertex','Index']);
const typeSub = {}, typeDup = new Set();
lib.scanDecls(map.defMacros).forEach(d => { if (!/^(class|struct|interface|enum|union)$/.test(d.kind) || d.name.length < 4 || GENERIC.has(d.name)) return; const s = classify(d.file); if (!s) return;
  if (typeSub[d.name] && typeSub[d.name] !== s) typeDup.add(d.name); else typeSub[d.name] = s; });
typeDup.forEach(n => delete typeSub[n]);
const blueSub = subById.Blue ? 'Blue' : null;
if (blueSub){ (data.SUBSYS.find(s => s.id === 'Blue').classes || []).forEach(c => { typeSub[c.n] = 'Blue'; });
  (map.externalTypes || []).forEach(n => { if (/^I?Blue[A-Z]/.test(n) && !typeSub[n]) typeSub[n] = 'Blue'; }); }
const typeNames = Object.keys(typeSub).sort((a, b) => b.length - a.length);
const typeRe = new RegExp('\\b(?:' + typeNames.map(lib.esc).join('|') + ')\\b', 'g');

// --- scan
const edge = {}, use = {};                         // "from|to" → includes {n, headers:{}, includers:{}} / type references {n, types:{}, files:{}}
const subFiles = {}, subLoc = {};
const unclassified = [], unresolvedTop = {}, ambiguous = {}, pendingUse = [];
let pchBlue = 0;
const incRe = /^\s*#\s*include\s*[<"]([^">]+)[">]/;
for (const f of files){
  const sub = classify(f);
  if (!sub){ unclassified.push(f); continue; }
  subFiles[sub] = (subFiles[sub] || 0) + 1;
  const src = fs.readFileSync(path.join(ROOT, f), 'utf8');
  subLoc[sub] = (subLoc[sub] || 0) + src.split('\n').length;
  for (const line of src.split('\n')){
    const m = incRe.exec(line); if (!m) continue;
    const inc = m[1].replace(/\\/g, '/'), base = path.basename(inc);
    if (/^stdafx\.h$/i.test(base)) continue;                                            // precompiled header: its contents are counted by the type-reference measure instead
    if (BLUE_INC.test(base) && blueSub){ const k = sub + '|Blue'; const e = (edge[k] = edge[k] || { from: sub, to: 'Blue', n: 0, headers: {}, includers: {} }); e.n++; e.headers['<' + base + '>'] = (e.headers['<' + base + '>'] || 0) + 1; e.includers[f] = (e.includers[f] || 0) + 1; continue; }
    const r = resolveInclude(inc, f);
    if (!r){ unresolvedTop[base] = (unresolvedTop[base] || 0) + 1; continue; }
    if (r.ambiguous){ ambiguous[inc] = r.ambiguous; continue; }
    const to = classify(r); if (!to || to === sub) continue;
    const k = sub + '|' + to; const e = (edge[k] = edge[k] || { from: sub, to, n: 0, headers: {}, includers: {} });
    e.n++; e.headers[r] = (e.headers[r] || 0) + 1; e.includers[f] = (e.includers[f] || 0) + 1;
  }
  // type references (deferred until every include is known, see below)
  pendingUse.push([f, sub, src]);
}
for (const [f, sub, src] of pendingUse){
  const b = blank(src); let m; typeRe.lastIndex = 0;
  const seen = {};
  while ((m = typeRe.exec(b))){ const to = typeSub[m[0]]; if (to === sub) continue; if (to === 'ShaderCompiler' && !edge[sub + '|ShaderCompiler']) continue; seen[m[0]] = (seen[m[0]] || 0) + 1; }
  Object.entries(seen).forEach(([name, n]) => { const to = typeSub[name]; const k = sub + '|' + to; const u = (use[k] = use[k] || { from: sub, to, n: 0, types: {}, files: {} });
    u.n += n; u.types[name] = (u.types[name] || 0) + n; u.files[f] = (u.files[f] || 0) + n; });
}
const top = (o, n) => Object.entries(o).sort((a, b) => b[1] - a[1] || (a[0] < b[0] ? -1 : 1)).slice(0, n);
const edges = Object.values(edge).sort((a, b) => b.n - a.n).map(e => ({ from: e.from, to: e.to, n: e.n, headers: top(e.headers, 15), includers: top(e.includers, 15), distinctHeaders: Object.keys(e.headers).length, distinctIncluders: Object.keys(e.includers).length }));
const uses = Object.values(use).sort((a, b) => b.n - a.n).map(u => ({ from: u.from, to: u.to, n: u.n, files: Object.keys(u.files).length, types: top(u.types, 15), topFiles: top(u.files, 15), distinctTypes: Object.keys(u.types).length }));
const ref = /const REPO='([^']+)', REF='([^']+)'/.exec(data.html);
// --- flow hand-offs: the third measure. Every codeable step of the control-flow explorer's flows is placed in a subsystem
//     (the class named in its fn when the architecture catalogue knows it, else the file its anchor resolves to, else the
//     flow's subsystem tag), and each edge / consecutive message whose two ends sit in different subsystems counts one hand-off.
const cf = require('../controlflow/audit');
const classSub = {};
data.SUBSYS.forEach(s => (s.classes || []).forEach(c => { classSub[c.n] = s.id; }));
Object.entries(data.MORE || {}).forEach(([sid, rows]) => (rows || []).forEach(r => { if (!classSub[r[0]]) classSub[r[0]] = sid; }));
Object.assign(classSub, map.classOverrides || {});
const TAGSUB = { scene: 'Eve-Support', object: 'Eve-Objects', children: 'Eve-Children', render: 'Core-Render', rendergraph: 'RenderJob', geometry: 'Core-Geometry', anim: 'Core-Animation', hal: 'trinityal', resources: 'Resources', shader: 'Shader', particle: 'Particle', post: 'PostProcess', controllers: 'Controllers', sof: 'Eve-Objects', picking: 'Eve-Support', shadercompiler: 'ShaderCompiler' };
function stepSub(files, fn, at, label, tag){
  const m = /^([A-Za-z_][A-Za-z0-9_]*)::/.exec(fn || ''); if (m && classSub[m[1]]) return { sub: classSub[m[1]], via: 'class' };
  let r = null; try { r = cf.resolve(files, fn, at, label); } catch (e) {}
  const file = r && r.status === 'OK' ? (r.file || (r.first && r.first.file)) : null;
  const s = file ? classify(file) : null; if (s) return { sub: s, via: 'file' };
  if (tag && TAGSUB[tag]) return { sub: TAGSUB[tag], via: 'tag' };
  return null;
}
const hand = {}, subFlowMap = {}, via = {}; let placed = 0, unplaced = 0;
for (const f of cf.FLOWS){
  const files = cf.loadFiles(f), tag = (f.subs || [])[0], subOf = {};
  const touch = s => { (subFlowMap[s] = subFlowMap[s] || {})[f.id] = (subFlowMap[s][f.id] || 0) + 1; };
  const add = (a, b, from, to) => { if (!a || !b || a === b) return; const k = a + '|' + b; const h = (hand[k] = hand[k] || { from: a, to: b, n: 0, flows: {}, samples: [] });
    h.n++; h.flows[f.id] = (h.flows[f.id] || 0) + 1; if (h.samples.length < 12) h.samples.push([f.id, from, to]); };
  const place = r => { if (!r){ unplaced++; return null; } placed++; via[r.via] = (via[r.via] || 0) + 1; touch(r.sub); return r.sub; };
  if (f.kind === 'activity'){
    (f.nodes || []).forEach(n => { if (n.kind === 'start' || n.kind === 'end') return; const s = place(stepSub(files, n.fn, n.at, n.label, tag)); if (s) subOf[n.id] = s; });
    const lbl = id => { const n = (f.nodes || []).find(x => x.id === id); return n ? (n.label || id) : id; };
    (f.edges || []).forEach(e => add(subOf[e.from], subOf[e.to], lbl(e.from), lbl(e.to)));
  } else if (f.kind === 'sequence'){
    const parts = f.participants || []; let prev = null, prevLbl = null;
    (f.steps || []).slice().sort((a, b) => a.n - b.n).forEach(s => { if (!s.label) return; const toP = parts.find(x => x.id === s.to) || {}; const pl = toP.label || '';
      const symFor = (/^[A-Z][A-Za-z0-9_]*$/.test(pl) ? pl + '::' : '') + s.label;
      const sub = place(stepSub(files, symFor, s.at, undefined, toP.sub || tag)); if (!sub) return;
      if (prev) add(prev, sub, prevLbl, s.label); prev = sub; prevLbl = s.label; });
  }
}
const title = id => (cf.byId[id] || {}).title || id;
const flows = Object.values(hand).sort((a, b) => b.n - a.n).map(h => ({ from: h.from, to: h.to, n: h.n, flows: Object.keys(h.flows).length, topFlows: top(h.flows, 15).map(([id, n]) => [id, title(id), n]), samples: h.samples }));
const subFlows = {}; Object.entries(subFlowMap).forEach(([s, m]) => { subFlows[s] = top(m, 400).map(([id, n]) => [id, title(id), n]); });

const out = {
  repo: ref ? ref[1] : 'carbonengine/trinity', ref: ref ? ref[2] : '', generated: new Date().toISOString().slice(0, 10),
  layers: layerOrder.map(id => ({ id, label: data.LAYERS[id].label, color: data.LAYERS[id].color })),
  subsystems: subs.map(s => ({ ...s, files: subFiles[s.id] || 0, loc: subLoc[s.id] || 0 })),
  edges, uses, flows, subFlows,
  flowStats: { flows: cf.FLOWS.length, placed, unplaced, via },
  typeNames: typeNames.length,
  unresolved: top(unresolvedTop, 25).map(([seg, n]) => ({ seg, n })),
  unclassified: unclassified.sort(),
};
if (process.argv.includes('--json')) fs.writeFileSync(OUT_JSON, JSON.stringify(out, null, 1));

// --- summary
const li = id => layerOrder.indexOf(subById[id].layer);
const upward = edges.filter(e => li(e.to) > li(e.from));
const mutual = edges.filter(e => edges.some(o => o.from === e.to && o.to === e.from) && e.from < e.to);
console.log(`scanned ${files.length} tracked sources (${unclassified.length} unclassified) → ${edges.length} subsystem pairs, ${edges.reduce((s, e) => s + e.n, 0)} cross-subsystem includes`);
console.log(`upward (lower layer includes higher): ${upward.length} pairs — ` + upward.map(e => e.from + '→' + e.to + '(' + e.n + ')').join(', '));
console.log(`mutual pairs: ${mutual.length} — ` + mutual.map(e => e.from + '⇄' + e.to).join(', '));
console.log(`flow hand-offs: ${flows.length} subsystem pairs, ${flows.reduce((s, e) => s + e.n, 0)} hand-offs over ${cf.FLOWS.length} flows; steps placed ${placed} (class ${via.class || 0} / file ${via.file || 0} / tag ${via.tag || 0}), unplaced ${unplaced}`);
console.log('top unresolved include roots: ' + out.unresolved.slice(0, 12).map(u => u.seg + '(' + u.n + ')').join(', '));
if (Object.keys(ambiguous).length) console.log('ambiguous includes (not counted): ' + Object.keys(ambiguous).length + ' e.g. ' + Object.keys(ambiguous).slice(0, 5).join(', '));
if (unclassified.length) console.log('unclassified files: ' + unclassified.slice(0, 10).join(', ') + (unclassified.length > 10 ? ' …' : ''));
// curated deps with no measured include, and measured pairs the curation lacks
const measured = new Set(edges.map(e => e.from + '|' + e.to));
const curatedMissing = []; subs.forEach(s => s.curated.forEach(c => { if (subById[c.to] && !measured.has(s.id + '|' + c.to)) curatedMissing.push(s.id + '→' + c.to); }));
console.log(`curated deps without a measured include: ${curatedMissing.length}` + (curatedMissing.length ? ' — ' + curatedMissing.join(', ') : ''));
const curatedSet = new Set(); subs.forEach(s => s.curated.forEach(c => curatedSet.add(s.id + '|' + c.to)));
const uncurated = edges.filter(e => !curatedSet.has(e.from + '|' + e.to) && e.n >= 5);
console.log(`measured pairs (≥5 includes) not in the curated deps: ${uncurated.length}` + (uncurated.length ? ' — ' + uncurated.map(e => e.from + '→' + e.to + '(' + e.n + ')').join(', ') : ''));

if (WRITE){
  let html = fs.readFileSync(HTML, 'utf8');
  const m = /const DEPS = [\s\S]*?;\n\/\* end DEPS \*\//.exec(html);
  if (!m) throw new Error('DEPS block not found in ' + HTML);
  html = html.replace(m[0], 'const DEPS = ' + JSON.stringify(out) + ';\n/* end DEPS */');
  fs.writeFileSync(HTML, html);
  console.log('wrote DEPS into ' + path.relative(ROOT, HTML));
}
