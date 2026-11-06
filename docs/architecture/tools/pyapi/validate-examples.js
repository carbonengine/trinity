#!/usr/bin/env node
// Checks the hand-written examples in tools/pyapi/examples/*.json against the API data:
//   node docs/architecture/tools/pyapi/scan-pyapi.js --json         # first: pyapi.json next to the scripts
//   node docs/architecture/tools/pyapi/validate-examples.js [Subsystem …]   # default: every examples/*.json
// Every name an example uses must exist (classes, members through the chained / mapped classes, module functions, package
// helpers, enum values); no placeholders (… / TODO / <…>), no f-strings (the syntax check compiles with the local python,
// which may be 2.7), no explicit __init__ calls, no construction of abstract / interface / singleton classes, at most 14 lines;
// a method example must call the method (a mapped __init__: construct the class); a null example needs a `why`.
'use strict';
const fs = require('fs'), path = require('path'), cp = require('child_process');
const api = JSON.parse(fs.readFileSync(path.join(__dirname, 'pyapi.json'), 'utf8'));
const EXDIR = path.join(__dirname, 'examples');
const byName = {}; api.classes.forEach(c => byName[c.name] = c);
const classSet = new Set(api.classes.map(c => c.name)), fnSet = new Set(api.functions.map(f => f.name)), helperSet = new Set(api.helpers.map(h => h.name));
const enumMap = Object.fromEntries(api.enums.map(e => [e.name, e.values || []]));
// enums registered values-on-module (plain BLUE_REGISTER_ENUM): no trinity.<Enum> object, each value is a module constant trinity.<VALUE>
const valuesOnly = new Set(api.enums.filter(e => e.onModule && !e.asObject).map(e => e.name));
const moduleValues = new Set(); api.enums.filter(e => valuesOnly.has(e.name)).forEach(e => (e.values || []).forEach(v => moduleValues.add(v)));
const PLACEHOLDER = /\.\.\.|…|\bTODO\b|<[a-z][a-z ]*>|\bFIXME\b/;
const allMethods = new Set(); api.classes.forEach(c => c.methods.forEach(m => allMethods.add(m.name)));
function members(cls){ const attrs = new Set(), methods = new Set(), seen = new Set(); let c = cls, n = 0; while (c && byName[c] && !seen.has(c) && n++ < 16){ seen.add(c); const k = byName[c]; k.attributes.concat(k.properties).forEach(a => attrs.add(a.name)); k.methods.forEach(m => methods.add(m.name)); k.interfaces.forEach(i => { if (byName[i]){ byName[i].attributes.concat(byName[i].properties).forEach(a => attrs.add(a.name)); byName[i].methods.forEach(m => methods.add(m.name)); } }); c = k.chainTo; } return { attrs, methods }; }
// an example is one string, or a list of { title, code }: every item is checked like a single example, and a list needs titles
function checkCode(ex, where, errs, mustCall){
  if (Array.isArray(ex)){ if (ex.length < 2) errs.push(where + ': a list needs at least two examples (use a string for one)'); ex.forEach((e, i) => { if (!e || !e.title) errs.push(where + ': example ' + (i + 1) + ' has no title'); checkOne(e && e.code, where + ' [' + ((e && e.title) || i + 1) + ']', errs, mustCall); }); return; }
  checkOne(ex, where, errs, mustCall);
}
function checkOne(code, where, errs, mustCall){
  if (typeof code !== 'string' || !code.trim()){ errs.push(where + ': empty'); return; }
  if (mustCall && !mustCall.test(code)) errs.push(where + ': example does not call it');
  const lines = code.split('\n'); if (lines.length > 14) errs.push(where + ': ' + lines.length + ' lines (max 14)');
  if (PLACEHOLDER.test(code)) errs.push(where + ': placeholder');
  if (/\bf"|\bf'/.test(code)) errs.push(where + ': f-string');
  if (/\.__init__\s*\(/.test(code)) errs.push(where + ': explicit __init__ call');
  let m; const re = /\btrinity\.([A-Za-z_]\w*)(\.([A-Za-z_]\w*))?/g;
  while ((m = re.exec(code))){ const n = m[1]; if (classSet.has(n)){ const c = byName[n]; const constructs = /^trinity\.\w+\s*\(/.test(code.slice(m.index)); if (constructs && c.construct !== 'concrete') errs.push(where + ': constructs non-concrete class trinity.' + n); if (constructs && c.singleton) errs.push(where + ': constructs singleton class trinity.' + n + ' (use trinity.' + c.singleton + ')'); continue; }
    if (fnSet.has(n) || helperSet.has(n) || moduleValues.has(n)) continue;
    if (valuesOnly.has(n)){ errs.push(where + ': trinity.' + n + ' does not exist — its values are module constants, write trinity.<VALUE>'); continue; }
    if (enumMap[n]){ if (m[3] && !enumMap[n].includes(m[3])) errs.push(where + ': enum value trinity.' + n + '.' + m[3] + ' does not exist'); continue; } errs.push(where + ': unknown name trinity.' + n); }
  // calls on objects outside the exposed API (blue.*, sm.GetService(...), uicore, servicelocator, Qt, stdlib …) are not ours to check
  const callRe = /\.([A-Za-z_]\w*)\s*\(/g; while ((m = callRe.exec(code))){ const n = m[1]; const before = code.slice(0, m.index); const recv = (before.match(/[\w.]*$/) || [''])[0]; const prev = before[before.length - recv.length - 1];
    if (/^(blue|sm|uicore|servicelocator|QtWidgets|QtCore|QtGui|os|sys|math|random|time|re|json|functools|itertools|logging|collections|six|self)\b/.test(recv) || prev === ')' || (api.jobMethods || []).includes(n)) continue;   // blue / services / call results / the Python RenderJob wrapper are not ours to check
    if (classSet.has(n)) continue;
    if (/^(append|remove|insert|extend|pop|clear|index|count|sort|keys|values|items|get|format|join|split|strip|lower|upper|replace|startswith|endswith|setdefault|update|FindScene|GetOrCreateScene|CreateFisRenderJob|LoadObject|SaveObject|GetResource|Wait|Delete)$/.test(n)) continue;
    if (recv && !/^(obj|scene|ship|trinity|child|mesh|job|cs|curve|effect|device|window|rt|tex|res)\b/.test(recv.split('.')[0]) && !/^trinity\./.test(recv)){ if (!allMethods.has(n) && !fnSet.has(n) && !helperSet.has(n)) warns.push(where + ': .' + n + '( is not a method of any exposed class (receiver ' + recv + ' may be a Qt / blue / Python object)'); continue; }
    if (/^(append|remove|insert|extend|pop|clear|index|count|sort|keys|values|items|get|format|join|split|strip|lower|upper|replace|startswith|endswith|setdefault|update|GetService|LoadObject|SaveObject|GetResource|Wait|Delete|FindScene|GetOrCreateScene|CreateFisRenderJob)$/.test(n)) continue; if (!allMethods.has(n) && !fnSet.has(n) && !helperSet.has(n)) errs.push(where + ': .' + n + '( is not a method of any exposed class'); }
  try { cp.execFileSync('python', ['-c', 'import sys; compile(sys.stdin.read(), "<ex>", "exec")'], { input: code, stdio: ['pipe', 'pipe', 'pipe'] }); } catch (e) { errs.push(where + ': syntax error: ' + String(e.stderr || e.message).trim().split('\n').pop()); }
}
const names = process.argv.slice(2).length ? process.argv.slice(2) : fs.readdirSync(EXDIR).filter(f => f.endsWith('.json') && f !== '_games.json').map(f => f.replace(/\.json$/, ''));   // _games.json is the per-game config
let fail = 0, total = 0, nulls = 0, warns = [];
for (const name of names){ const errs = []; warns = []; let o; try { o = JSON.parse(fs.readFileSync(path.join(EXDIR, name + '.json'), 'utf8')); } catch (e) { console.log('FAIL ' + name + ': ' + e.message); fail++; continue; }
  (o.classes || []).forEach(ec => { const c = byName[ec.name]; if (!c){ errs.push('class ' + ec.name + ': not an exposed class'); return; } if (ec.usage) checkCode(ec.usage, ec.name + ' usage', errs); const mem = members(ec.name);
    (ec.methods || []).forEach(x => { if (!mem.methods.has(x.name)){ errs.push(ec.name + '.' + x.name + ': not a method of this class'); return; } if (x.example === null){ nulls++; if (!x.why) errs.push(ec.name + '.' + x.name + ': null without why'); return; } total++;
      checkCode(x.example, ec.name + '.' + x.name, errs, x.name === '__init__' ? new RegExp('trinity\\.' + ec.name + '\\s*\\(') : new RegExp('\\.' + x.name + '\\s*\\(')); });
    (ec.attributes || []).forEach(a => { if (!mem.attrs.has(a.name)) errs.push(ec.name + '.' + a.name + ': not an attribute of this class'); else { total++; checkCode(a.example, ec.name + '.' + a.name, errs); } }); });
  (o.functions || []).forEach(x => { if (!fnSet.has(x.name)){ errs.push('function ' + x.name + ': unknown'); return; } if (x.example === null){ nulls++; return; } total++; checkCode(x.example, 'function ' + x.name, errs, new RegExp('\\b' + x.name + '\\b')); });
  (o.helpers || []).forEach(x => { if (!helperSet.has(x.name)){ errs.push('helper ' + x.name + ': unknown'); return; } if (x.example === null){ nulls++; return; } total++; checkCode(x.example, 'helper ' + x.name, errs, new RegExp('\\b' + x.name + '\\b')); });
  if (errs.length){ fail++; console.log('FAIL ' + name + '\n  ' + errs.slice(0, 40).join('\n  ') + (errs.length > 40 ? '\n  … ' + (errs.length - 40) + ' more' : '')); } else console.log('OK ' + name + (warns.length ? ' · ' + warns.length + ' warning(s), e.g. ' + warns[0] : '')); }
console.log((fail ? '!!! ' + fail + ' file(s) with problems' : 'ALL GOOD') + ' — ' + total + ' examples checked, ' + nulls + ' entries declared without one');
process.exit(fail ? 1 : 0);
