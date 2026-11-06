#!/usr/bin/env node
// Audits docs/architecture/trinity-ship-composition.html after engine changes:
//   node docs/architecture/tools/ship/audit.js
// Checks the hand-written PARTS and PIPE literals of the page: every `at` anchor is a verbatim code line that is still on
// its recorded `line` in its `file` (the message names the new line when code moved), every class in `cls` is an exposed Python class
// (tools/pyapi/pyapi.json, made by scan-pyapi.js --json) or a declared C++ class (tools/_declmap.txt), every flow id in
// `flows` exists in the control-flow explorer, every subsystem in `subs` exists in the architecture explorer, every
// `count` key is one the page defines, and the SHIPDATA block was generated for the same ref as the page claims.
'use strict';
const fs = require('fs'), path = require('path');
const ROOT = path.resolve(__dirname, '..', '..', '..', '..');
const HTML = path.join(ROOT, 'docs/architecture/trinity-ship-composition.html');
const html = fs.readFileSync(HTML, 'utf8');
function literal(name){ const m = new RegExp('const ' + name + ' = ([\\s\\S]*?);\\s*/\\* end ' + name + ' \\*/').exec(html); if (!m) throw new Error('no ' + name + ' literal'); return new Function('return (' + m[1] + ')')(); }
const PARTS = literal('PARTS'), PIPE = literal('PIPE'), SHIPDATA = literal('SHIPDATA');
const counts = (html.match(/const COUNTS = \{([\s\S]*?)\n\};/) || ['', ''])[1]; const countKeys = new Set([...counts.matchAll(/(?:^|,)\s*([A-Za-z]\w*):\s*c\s*=>/gm)].map(m => m[1]));   // several keys per line
const cf = require('../controlflow/audit.js'); const flows = cf.byId;
let subs = new Set(); try { const lib = require('../explorer-lib.js'); const d = lib.getData ? lib.getData() : null; if (d && d.SUBSYS) d.SUBSYS.forEach(s => subs.add(s.id)); } catch (e) {}
if (!subs.size){ const ex = fs.readFileSync(path.join(ROOT, 'docs/architecture/trinity-architecture-explorer.html'), 'utf8'); [...ex.matchAll(/\bid:\s*"([A-Z][\w-]*)"/g)].forEach(m => subs.add(m[1])); }
let classes = new Set(); try { JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'pyapi', 'pyapi.json'), 'utf8')).classes.forEach(c => classes.add(c.name)); } catch (e) {}
try { const t = fs.readFileSync(path.join(__dirname, '..', '_declmap.txt'), 'utf8'); const m = /const DECL_FILE = (\{[\s\S]*?\});/.exec(t); if (m) Object.keys(JSON.parse(m[1])).forEach(c => classes.add(c)); } catch (e) {}
// a class that is neither exposed to Python nor in the curated declaration map is accepted when the engine source declares it
const { execSync } = require('child_process'); const declared = {}; function isClass(c){ if (classes.has(c)) return true; if (declared[c] !== undefined) return declared[c];
  try { const out = execSync('git grep -lE "^\\s*((class|struct)\\s+(BLUE_API\\s+|TRINITY_API\\s+)?' + c + '\\b|BLUE_INTERFACE\\(\\s*' + c + '\\s*\\))" -- "*.h" "*.hpp" "*.cpp"', { cwd: ROOT, stdio: ['ignore', 'pipe', 'ignore'] }).toString().trim(); return declared[c] = out.length > 0; } catch (e) { return declared[c] = false; } }   // classes, structs and Blue interfaces
const fileCache = {}; const load = p => fileCache[p] !== undefined ? fileCache[p] : (fileCache[p] = (() => { try { return fs.readFileSync(path.join(ROOT, p), 'utf8').split(/\r?\n/); } catch (e) { return null; } })());
const problems = [], warns = []; let parts = 0, anchors = 0;
const gameIds = new Set((SHIPDATA.games || []).map(g => g.id).concat(['frontier', 'eve']));   // the scanner's games, even when a workspace was skipped
function check(p, where){ parts++;
  if (p.at){ anchors++; if (!p.file) problems.push(where + ': at without file'); else { const lines = load(p.file); if (!lines) problems.push(where + ': file missing ' + p.file); else { const hits = lines.map((l, i) => l.indexOf(p.at) >= 0 ? i + 1 : 0).filter(Boolean);
    // the anchor must still be on its recorded line; a line that repeats elsewhere in the file is fine as long as the recorded one still holds it
    if (!hits.length) problems.push(where + ': anchor not found in ' + p.file + ': ' + p.at); else if (!p.line) problems.push(where + ': anchor without a line number'); else if (!hits.includes(p.line)) problems.push(where + ': line is ' + p.line + ' but the anchor is now at ' + hits.slice(0, 4).join(', ') + ' in ' + p.file); } } }
  else if (p.file) warns.push(where + ': file without an at anchor');
  (Array.isArray(p.cls) ? p.cls : p.cls ? [p.cls] : []).forEach(c => { if (!isClass(c)) problems.push(where + ': unknown class ' + c); });
  (p.flows || []).forEach(f => { if (!flows[f]) problems.push(where + ': unknown flow ' + f); });
  (p.subs || []).forEach(s => { if (!subs.has(s)) problems.push(where + ': unknown subsystem ' + s); });
  if (p.count && typeof p.count === 'string' && !countKeys.has(p.count)) problems.push(where + ': unknown count key ' + p.count);
  if (!p.origin || !/^(sof|client|engine|data)$/.test(p.origin)) problems.push(where + ': origin must be sof / client / engine / data');
  (p.only || []).concat(Object.keys(p.games || {})).forEach(g => { if (!gameIds.has(g)) problems.push(where + ': unknown game ' + g + ' (only / games)'); });
  (p.children || []).forEach(c => check(c, where + ' > ' + c.id)); }
const ids = new Set(); (function walk(l){ l.forEach(p => { if (ids.has(p.id)) problems.push('duplicate part id ' + p.id); ids.add(p.id); if (p.children) walk(p.children); }); })(PARTS);
PARTS.forEach(p => check(p, p.id));
PIPE.forEach(s => { (s.flows || []).forEach(f => { if (!flows[f]) problems.push('pipe ' + s.id + ': unknown flow ' + f); }); (s.subs || []).forEach(x => { if (!subs.has(x)) problems.push('pipe ' + s.id + ': unknown subsystem ' + x); }); });
const games = SHIPDATA.games || [];
if (!games.length) problems.push('SHIPDATA has no games (run scan-ship.js --write)');
const pageRef = (html.match(/REF = SHIPDATA\.ref \|\| '([^']+)'/) || [])[1]; if (SHIPDATA.ref && pageRef && SHIPDATA.ref !== pageRef) warns.push('SHIPDATA.ref ' + SHIPDATA.ref + ' differs from the page fallback ' + pageRef);
games.forEach(g => { if (!(g.examples || []).length) problems.push(g.label + ': no examples');
  (g.examples || []).forEach(e => { if (e.missing && e.missing.length) problems.push(g.label + ' example ' + e.dna + ': missing data ' + e.missing.join(', ')); });
  if (g.survey && g.survey.failed && g.survey.failed.length) warns.push(g.label + ': ' + g.survey.failed.length + ' hull file(s) the parser could not read: ' + g.survey.failed.slice(0, 5).join(', ')); });
console.log('parts ' + parts + ' · anchors ' + anchors + ' · pipe stages ' + PIPE.length + ' · games ' + games.map(g => g.label + ' (' + (g.examples || []).length + ' examples, ' + (g.survey ? g.survey.hulls : 0) + ' hulls)').join(', ') + ' · classes known ' + classes.size + ' · flows ' + Object.keys(flows).length + ' · subsystems ' + subs.size);
warns.forEach(w => console.log('warn: ' + w)); problems.forEach(p => console.log('PROBLEM: ' + p));
console.log(problems.length ? '!!! ' + problems.length + ' problem(s)' : 'ALL GOOD'); process.exit(problems.length ? 1 : 0);
