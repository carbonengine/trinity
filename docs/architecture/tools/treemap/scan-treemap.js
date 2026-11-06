#!/usr/bin/env node
// Counts the lines of every tracked source file and splices the result into docs/architecture/trinity-code-treemap.html.
//
//   node docs/architecture/tools/treemap/scan-treemap.js [--json] [--write]
//
//   --json   also write treemap.json next to this script (for inspection; the page embeds the same data)
//   --write  splice `const TREE = {...}` into the page
//
// Sources: every git-tracked C / C++ / Objective-C++ file (.c .cpp .cc .cxx .h .hpp .hxx .inl .mm), shader source (.fx .fxh
// .hlsl .psh .csh .vsh .gsh .hsh .dsh .metal) and the shader compiler's grammar (.y). Lines are split into code, comment-only
// and blank: a line is code when anything outside comments and whitespace is on it; comments are // and /* */ (string and
// character literals respected), # for the few Python files. The tree is layer → subsystem → folder → file, with the
// architecture explorer's classifier (tools/subsystem-map.js; an X_Blue.cpp shim counts for X's subsystem). What it leaves out
// goes to three groups outside the layer model: Shaders (the shaders/ tree and shader stages elsewhere that no subsystem
// claims), Engine glue (precompiled header, module entry, version headers and the few unclassified C++ files) and Tests.
'use strict';
const fs = require('fs'), path = require('path'), cp = require('child_process');
const lib = require('../explorer-lib');
const map = require('../subsystem-map');
const ROOT = lib.ROOT;
const HTML = path.join(ROOT, 'docs/architecture/trinity-code-treemap.html');
const OUT_JSON = path.join(__dirname, 'treemap.json');
const argv = process.argv.slice(2);

const data = lib.getData();
const layerOrder = Object.keys(data.LAYERS);   // found, asset, render, anim, scene (bottom → top)
const subById = {}; data.SUBSYS.forEach(s => subById[s.id] = s);
const classifyRaw = lib.makeClassifier(map);
const classify = f => classifyRaw('', f) || classifyRaw('', f.replace(/_Blue2?\.(cpp|h)$/i, '.$1'));
const LANG = [ [/\.(c|cpp|cc|cxx)$/i, 'C++'], [/\.(h|hpp|hxx|inl)$/i, 'C++ header'], [/\.mm$/i, 'Objective-C++'],
  [/\.(fx|fxh|hlsl|psh|csh|vsh|gsh|hsh|dsh)$/i, 'HLSL'], [/\.metal$/i, 'Metal'], [/\.y$/i, 'grammar'], [/\.py$/i, 'Python'] ];
const langOf = f => (LANG.find(([re]) => re.test(f)) || [null, null])[1];
const SHADER = /\.(fx|fxh|hlsl|psh|csh|vsh|gsh|hsh|dsh|metal)$/i;
const EXTRA = { shaders: { label: 'Shaders', color: '#a16207', note: 'Shader source outside the subsystem model: the shaders/ tree (HLSL effects and includes) and shader stages no subsystem claims.' },
                glue: { label: 'Engine glue', color: '#475569', note: 'Files the subsystem classifier leaves out: precompiled header, module entry, version and resource headers, and a few unclassified C++ files.' },
                tests: { label: 'Tests', color: '#334155', note: 'Unit and integration tests (tests/ folders), not part of the shipped engine.' } };

// --- line counts: code / comment-only / blank, with a small C lexer (strings and char literals respected)
// A "data" line is a code line holding nothing but numeric literals, commas, braces and signs — embedded tables such as the
// 30 000-line font bitmap in TriDebugTextRendererBitmaps.h — counted apart so it does not pass for code.
const DATA_LINE = /^[\s{}(),;+\-]*(?:(?:0[xX][0-9a-fA-F]+|\d+(?:\.\d*)?(?:[eE][+\-]?\d+)?)[uUlLfF]*[\s{}(),;+\-]*)+$/;
function countC(text){ let code = 0, comment = 0, blank = 0, data = 0, inBlock = false;
  for (const raw of text.split(/\r?\n/)){ const line = raw; let hasCode = false, hasComment = inBlock, i = 0, q = null, kept = '';
    if (!line.trim() && !inBlock){ blank++; continue; }
    while (i < line.length){ const c = line[i], d = line[i + 1];
      if (inBlock){ if (c === '*' && d === '/'){ inBlock = false; i += 2; continue; } i++; continue; }
      if (q){ if (c === '\\'){ kept += c + (d || ''); i += 2; continue; } if (c === q) q = null; kept += c; i++; continue; }
      if (c === '/' && d === '/'){ hasComment = true; break; }
      if (c === '/' && d === '*'){ inBlock = true; hasComment = true; i += 2; continue; }
      if (c === '"' || c === "'"){ q = c; hasCode = true; kept += c; i++; continue; }
      if (!/\s/.test(c)) hasCode = true; kept += c; i++; }
    if (hasCode){ if (DATA_LINE.test(kept)) data++; else code++; } else if (hasComment) comment++; else blank++; }
  return { code, comment, blank, data }; }
function countPy(text){ let code = 0, comment = 0, blank = 0; for (const l of text.split(/\r?\n/)){ const t = l.trim(); if (!t) blank++; else if (t.startsWith('#')) comment++; else code++; } return { code, comment, blank, data: 0 }; }

// --- files
const files = cp.execSync('git ls-files', { cwd: ROOT, maxBuffer: 1 << 28 }).toString().split('\n').filter(Boolean)
  .filter(f => langOf(f) && !/^docs\//.test(f) && !/^vendor\//.test(f) && !/\.py$/i.test(f) || /^shadercompiler\/.*\.py$/i.test(f) || /^python\/.*\.py$/i.test(f));
const rows = [];
for (const f of files){ let text; try { text = fs.readFileSync(path.join(ROOT, f), 'utf8'); } catch (e) { continue; }
  const lang = langOf(f); const n = lang === 'Python' ? countPy(text) : countC(text);
  let group, sub = null;
  if (/(^|\/)tests?\//i.test(f)) group = 'tests';
  else { sub = classify(f); if (sub && subById[sub]) group = subById[sub].layer; else { sub = null; group = SHADER.test(f) ? 'shaders' : 'glue'; } }
  rows.push({ f, lang, group, sub, ...n }); }

// --- tree: group → subsystem → folder → file. Leaves: [name, code, comment, blank, lang index, data]
const langs = [...new Set(rows.map(r => r.lang))];
const tree = { id: '', name: 'Trinity', kids: [] };
const getKid = (node, id, name, extra) => { let k = node.kids.find(x => x.id === id); if (!k){ k = { id, name, kids: [], ...extra }; node.kids.push(k); } return k; };
for (const r of rows){
  const gInfo = data.LAYERS[r.group] ? { kind: 'layer', color: data.LAYERS[r.group].color } : { kind: 'extra', color: EXTRA[r.group].color, note: EXTRA[r.group].note };
  const g = getKid(tree, r.group, data.LAYERS[r.group] ? data.LAYERS[r.group].label : EXTRA[r.group].label, gInfo);
  const s = r.sub ? getKid(g, r.group + '/' + r.sub, subById[r.sub].label || r.sub, { kind: 'sub', sub: r.sub, purpose: subById[r.sub].purpose || '' }) : g;
  const dir = path.posix.dirname(r.f);
  const d = getKid(s, s.id + '/' + dir, dir, { kind: 'dir' });
  d.files = d.files || []; d.files.push([path.posix.basename(r.f), r.code, r.comment, r.blank, langs.indexOf(r.lang), r.data]); }
// a subsystem or group with a single folder skips the folder level
(function flatten(n){ (n.kids || []).forEach(flatten); if (n.kind !== 'dir' && n.kids.length === 1 && n.kids[0].kind === 'dir' && !(n.files || []).length){ n.files = n.kids[0].files; n.dir = n.kids[0].name; n.kids = []; } })(tree);
// order: groups by layer (bottom → top) then the extra groups; everything else by size
const sum = n => (n.files || []).reduce((s, x) => s + x[1], 0) + (n.kids || []).reduce((s, k) => s + sum(k), 0);
tree.kids.sort((a, b) => (layerOrder.includes(a.id) ? layerOrder.indexOf(a.id) : 9 + Object.keys(EXTRA).indexOf(a.id)) - (layerOrder.includes(b.id) ? layerOrder.indexOf(b.id) : 9 + Object.keys(EXTRA).indexOf(b.id)));
(function order(n){ (n.kids || []).forEach(order); if (n !== tree) n.kids.sort((a, b) => sum(b) - sum(a)); if (n.files) n.files.sort((a, b) => b[1] - a[1]); })(tree);

let ref = '?'; try { ref = require('../controlflow/audit.js').REF; } catch (e) {}
const tot = rows.reduce((s, r) => ({ code: s.code + r.code, comment: s.comment + r.comment, blank: s.blank + r.blank, data: s.data + r.data }), { code: 0, comment: 0, blank: 0, data: 0 });
const out = { repo: 'carbonengine/trinity', ref, generated: new Date().toISOString().slice(0, 10), langs, totals: { files: rows.length, ...tot },
  layers: layerOrder.map(id => ({ id, label: data.LAYERS[id].label, color: data.LAYERS[id].color })), extra: Object.keys(EXTRA).map(id => ({ id, ...EXTRA[id] })), tree };
const bySub = {}; rows.forEach(r => { const k = r.sub || r.group; bySub[k] = (bySub[k] || 0) + r.code; });
console.log('files ' + rows.length + ' · code lines ' + tot.code + ' · comment ' + tot.comment + ' · blank ' + tot.blank + ' · data (numeric tables) ' + tot.data + ' · languages ' + langs.join(', '));
console.log('largest: ' + Object.entries(bySub).sort((a, b) => b[1] - a[1]).slice(0, 8).map(([k, v]) => k + ' ' + v).join(' · '));
console.log('outside the subsystems: ' + Object.keys(EXTRA).map(k => EXTRA[k].label + ' ' + rows.filter(r => r.group === k).length + ' files').join(' · '));
if (argv.includes('--json')) fs.writeFileSync(OUT_JSON, JSON.stringify(out, null, 1));
if (argv.includes('--write')){ const html = fs.readFileSync(HTML, 'utf8'); const re = /const TREE = [\s\S]*?;\s*\/\* end TREE \*\//; if (!re.test(html)) throw new Error('no TREE block in ' + HTML);
  fs.writeFileSync(HTML, html.replace(re, () => 'const TREE = ' + JSON.stringify(out) + '; /* end TREE */')); console.log('wrote TREE into ' + path.relative(ROOT, HTML)); }
