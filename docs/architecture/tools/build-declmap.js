// Regenerate the DECL_FILE map (typeName -> declaring-file basename) that the code viewer uses to open the right file
// for a type that has no ClassName.h/.cpp of its own (it's declared inside another file).
//
//   node docs/architecture/tools/build-declmap.js            # writes _declmap.txt (the const DECL_FILE = {…} line)
//   node docs/architecture/tools/build-declmap.js --write     # also splices it straight into the explorer HTML
//
// For every node/base name in SUBSYS+MORE that lacks its own file, it finds the tracked source that DEFINES it
// (BLUE_* macro, struct/class/union/enum definition, or comma-arg generator macro) and records that file's basename.
// Names with their own file, or with no definition in the repo (external Blue/vcpkg, nested ::), are left out.
'use strict';
const fs = require('fs'), path = require('path');
const lib = require('./explorer-lib');

const { html, SUBSYS, MORE } = lib.getData();

// the full set of names the viewer may open (nodes + referenced bases/holds/edge endpoints)
const names = new Set();
const addStr = s => String(s).split(',').map(x => x.trim()).filter(Boolean).forEach(n => names.add(n));
SUBSYS.forEach(s => { (s.classes || []).forEach(c => { names.add(c.n); (c.b || []).forEach(b => names.add(b)); (c.h || []).forEach(h => names.add(h)); });
  (s.edges || []).forEach(e => { names.add(e[0]); names.add(e[1]); }); });
Object.keys(MORE).forEach(k => (MORE[k] || []).forEach(row => { names.add(row[0]); if (row[2]) addStr(row[2]); }));

const F = lib.trackedSources().map(p => ({ p, ext: path.extname(p).toLowerCase(),
  base: path.basename(p).replace(/\.[^.]+$/, ''), text: fs.readFileSync(path.join(lib.ROOT, p), 'utf8') }));
const baseSet = new Set(F.map(f => f.base.toLowerCase()));
const esc = lib.esc;
// strong = a real DEFINITION (whitelisted BLUE definition macro, or struct/class/union/enum followed by ':'/'{'/EOL)
function strongRe(n){ const e = esc(n);
  return new RegExp('(?:\\bBLUE_(?:CLASS|INTERFACE|ABSTRACT_CLASS|ABSTRACTCLASS|TEMPLATE_CLASS|SINGLETON|STRUCT)\\(\\s*' + e + '\\s*\\))|(?:\\b(?:struct|class|union)\\s+' + e + '\\b(?:\\s+final)?\\s*(?::|\\{|$))|(?:\\benum(?:\\s+class)?\\s+' + e + '\\b\\s*(?::|\\{))', 'm'); }
// weak = a generator macro that DEFINES a type, taking the name as first of MULTIPLE args (comma after the name)
function weakRe(n){ return new RegExp('\\b[A-Z][A-Z0-9_]*\\(\\s*' + esc(n) + '\\s*,', 'm'); }
function pick(name, re){ let best = null, bestScore = -1e9;
  for (const f of F){ if (!f.text.includes(name) || !re.test(f.text)) continue;
    let s = 0; if (f.ext === '.h') s += 20; if (/_blue\./i.test(f.p)) s -= 40; s -= f.p.length * 0.001;
    if (s > bestScore){ bestScore = s; best = f; } }
  return best; }

const DECL_FILE = {}; let direct = 0, unresolved = 0;
for (const name of [...names].sort()){
  if (/[^A-Za-z0-9_]/.test(name)) { unresolved++; continue; }         // ::, <>, spaces → external/nested
  if (baseSet.has(name.toLowerCase())) { direct++; continue; }         // has its own file
  let f = pick(name, strongRe(name)) || pick(name, weakRe(name));
  if (f) DECL_FILE[name] = f.base; else unresolved++;
}
const out = {}; Object.keys(DECL_FILE).sort().forEach(n => { if (DECL_FILE[n].toLowerCase() !== n.toLowerCase()) out[n] = DECL_FILE[n]; });
const line = 'const DECL_FILE = ' + JSON.stringify(out) + ';';
fs.writeFileSync(path.join(__dirname, '_declmap.txt'), line + '\n');

let wrote = false;
if (process.argv.includes('--write')){
  const re = /const DECL_FILE = \{[\s\S]*?\};/;
  if (!re.test(html)) throw new Error('could not find the `const DECL_FILE = {…};` line in the HTML');
  fs.writeFileSync(lib.HTML, html.replace(re, line)); wrote = true;
}
console.log(JSON.stringify({ totalNames: names.size, filesScanned: F.length, hasOwnFile: direct,
  overrideEntries: Object.keys(out).length, unresolvedExternal: unresolved,
  output: wrote ? 'spliced into ' + path.relative(lib.ROOT, lib.HTML) : 'docs/architecture/tools/_declmap.txt (use --write to splice into the HTML)' }, null, 1));
