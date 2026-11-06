#!/usr/bin/env node
// Enumerates Trinity's Python-facing surface from the Blue exposure macros and (with --write) splices it into
// docs/architecture/trinity-python-api.html as `const API = {...}`.
//
//   node docs/architecture/tools/pyapi/scan-pyapi.js [--frontier <workspace>] [--eve <workspace>] [--json] [--write]
//
//   Two games use Trinity from Python, each from its own synced Perforce workspace (read as files, never through p4):
//   --frontier   default C:/Perforce/christophv-wfh_streams (also accepted as --workspace). Frontier is the base game of the
//                page: the singletons and helpers of its packages/trinity (trinity.device, trinity.Load, …) and the attribute
//                types of its module stub feed the page, and the hand-written examples are written for it.
//   --eve        default C:/Perforce/christophvlad_remote/eve/branches/development/MAINLINE
//   Per game: usages-<game>.json (made by scan-usages.js) gives the call sites; the game's known build flags
//   (examples/_games.json `flags`) decide which #if-guarded exposures it lacks; the examples are adapted (examples/_games.json
//   `replace`) and checked against the game's res folders, SOF data and those flags. EVE pins its own engine fork (carbon.json),
//   which is not compared here. A workspace that is not on disk is left out; the page then shows one game.
//   --json       also write pyapi.json next to this script (scan-usages.js and validate-examples.js read it)
//   --write      splice the data into the HTML
//
// Every tracked .cpp is scanned for EXPOSURE_BEGIN( Class, doc ) … EXPOSURE_END() / EXPOSURE_CHAINTO( Parent ) blocks and the
// MAP_* macros inside them (BlueExposureMacros.h / BlueExposureMacrosPython.h of carbon-blueexposure), for module-level
// MAP_FUNCTION[_AND_WRAP]( "name", func, doc ), BLUE_REGISTER_ENUM[_EX]( "Name", … ) and BLUE_DEFINE_EXCEPTION( Name, Base ).
// Comments are blanked, string literals kept and concatenated; local helper macros of a shim (SOCKET_PARAM_EXPOSE_TO_BLUE,
// VOLUME_ATTRIBUTE_DEFINE, COLOR_DEFINE …) are expanded textually, with #param stringizing and ## pasting. Each class is
// placed in a subsystem with the architecture explorer's classifier (an X_Blue.cpp shim counts for X's subsystem).
// Call signatures come from the C++ declaration (own header, then the chained-to classes' and interfaces' headers), from
// PyArg_ParseTuple format strings for raw PyObject* functions, and from the docstrings' :param / :type / :rtype lines
// (which is what the live module shows as the signature) — docstring names win when the counts agree.
'use strict';
const fs = require('fs'), path = require('path');
const lib = require('../explorer-lib');
const map = require('../subsystem-map');
const ROOT = lib.ROOT;
const HTML = path.join(ROOT, 'docs/architecture/trinity-python-api.html');
const OUT_JSON = path.join(__dirname, 'pyapi.json');
const argv = process.argv.slice(2); const opt = n => { const i = argv.indexOf(n); return i >= 0 ? argv[i + 1] : null; };
const WRITE = argv.includes('--write');
// the module stub of a workspace: the newest graphics-API variant it has (dx12 before dx11)
const findStub = ws => { const d = path.join(ws, 'packages/stubgen/stubs'); if (!fs.existsSync(d)) return null; const fs2 = fs.readdirSync(d).filter(f => /^_trinity_\w+_internal_stub\.py$/.test(f)).sort((a, b) => (/dx12/.test(b) - /dx12/.test(a)) || (a < b ? -1 : 1)); return fs2.length ? path.join(d, fs2[0]) : null; };
const engineOf = ws => { try { const m = /"carbon_trinity"\s*:\s*"([^"]+)"/.exec(fs.readFileSync(path.join(ws, 'carbon.json'), 'utf8')); return m ? m[1] : null; } catch (e) { return null; } };
const GAMES = [ { id: 'frontier', label: 'Frontier', workspace: opt('--frontier') || opt('--workspace') || 'C:/Perforce/christophv-wfh_streams' },
                { id: 'eve', label: 'EVE', workspace: opt('--eve') || 'C:/Perforce/christophvlad_remote/eve/branches/development/MAINLINE' } ]
  .filter(g => fs.existsSync(g.workspace)).map(g => ({ ...g, workspace: g.workspace.replace(/\\/g, '/'), stub: findStub(g.workspace), engine: engineOf(g.workspace), usages: path.join(__dirname, 'usages-' + g.id + '.json') }));
const BASE = GAMES.find(g => g.id === 'frontier') || GAMES[0] || null;   // whose package, stub types and examples the page is built on
const WORKSPACE = BASE ? BASE.workspace : null;
const STUB = BASE ? BASE.stub : null;

const data = lib.getData();
const subs = data.SUBSYS.map(s => ({ id: s.id, label: s.label, layer: s.layer }));
const subById = {}; subs.forEach(s => subById[s.id] = s);
const classifyRaw = lib.makeClassifier(map);
const classify = file => classifyRaw('', file) || classifyRaw('', file.replace(/_Blue2?\.(cpp|h)$/i, '.$1'));
const files = lib.trackedSources();
const byBase = {}; files.forEach(f => { const b = path.basename(f).replace(/\.[^.]+$/, ''); (byBase[b] = byBase[b] || []).push(f); });
const ref = /const REPO='([^']+)', REF='([^']+)'/.exec(data.html);
const esc = s => s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

// ---- lexing helpers (strings kept, comments blanked)
function blankComments(src){ return src.replace(/\/\*[\s\S]*?\*\//g, m => m.replace(/[^\n]/g, ' ')).replace(/(^|[^:"'])\/\/[^\n]*/g, (m, p) => p + ' '.repeat(m.length - p.length)); }
function readCall(src, i){            // src[i] is the '(' after a macro name → returns {args:[…], end}
  let depth = 0, k = i, str = null, e = false, start = i + 1; const args = [];
  for (; k < src.length; k++){ const c = src[k];
    if (str){ if (e) e = false; else if (c === '\\') e = true; else if (c === str) str = null; continue; }
    if (c === '"' || c === "'"){ str = c; continue; }
    if (c === '(' || c === '[' || c === '{') depth++;
    else if (c === ')' || c === ']' || c === '}'){ depth--; if (depth === 0){ args.push(src.slice(start, k)); return { args: args.map(a => a.trim()), end: k + 1 }; } }
    else if (c === ',' && depth === 1){ args.push(src.slice(start, k)); start = k + 1; } }
  return null;
}
function strArg(a){                   // "lit" "lit" … → text; anything else → null
  if (!a || a[0] !== '"') return null; let out = '', k = 0;
  while (k < a.length){ if (a[k] !== '"'){ k++; continue; } k++; let s = '';
    while (k < a.length && a[k] !== '"'){ if (a[k] === '\\' && k + 1 < a.length){ const n = a[k + 1]; s += n === 'n' ? '\n' : n === 't' ? '\t' : n; k += 2; } else { s += a[k]; k++; } }
    out += s; k++; }
  return out;
}
const FLAGS = ['READ', 'WRITE', 'READWRITE', 'NOTIFY', 'HIDDEN', 'PERSIST', 'RPERSIST', 'PERSISTONLY', 'FLAGS', 'ENUM'];
function flagsOf(a){ const f = new Set(); FLAGS.forEach(x => { if (new RegExp('\\b' + x + '\\b').test(a || '')) f.add(x); }); if (f.has('READWRITE')){ f.delete('READWRITE'); f.add('READ'); f.add('WRITE'); } if (f.has('PERSISTONLY')){ f.delete('PERSISTONLY'); f.add('HIDDEN'); f.add('PERSIST'); } return [...f].sort(); }

// ---- header text + member types (best-effort)
const hdrCache = {};
const headersOf = cls => (byBase[cls] || []).filter(f => /\.(h|hpp)$/i.test(f)).map(h => hdrCache[h] = hdrCache[h] !== undefined ? hdrCache[h] : blankComments(fs.readFileSync(path.join(ROOT, h), 'utf8')));
function memberType(cls, member){
  if (!member) return null;
  for (const txt of headersOf(cls)){ const m = new RegExp('(?:^|\\n)[ \\t]*((?:[A-Za-z_][\\w:<>,\\s\\*&]*?))\\s+' + esc(member) + '\\s*(?:=[^;]*|\\{[^}]*\\})?\\s*;').exec(txt);
    if (m){ let ty = m[1].replace(/\s+/g, ' ').replace(/\b(public|protected|private)\s*:\s*/g, '').replace(/^(static|mutable|volatile|const)\s+/g, '').trim();
      if (ty.length < 60 && !/[{};]/.test(ty) && !/^(return|else|delete|new|throw|case|goto|break|continue)\b/.test(ty)) return ty; } }
  return null;
}

// ---- call signatures
function splitTop(s){ const out = []; let d = 0, start = 0; for (let k = 0; k < s.length; k++){ const c = s[k]; if (c === '<' || c === '(' || c === '[') d++; else if (c === '>' || c === ')' || c === ']') d--; else if (c === ',' && d === 0){ out.push(s.slice(start, k)); start = k + 1; } } out.push(s.slice(start)); return out.map(x => x.trim()).filter(Boolean); }
function parseParams(list){ return splitTop(list).filter(p => p !== 'void').map(p => { let def = null; const eq = p.indexOf('='); if (eq >= 0){ def = p.slice(eq + 1).trim(); p = p.slice(0, eq).trim(); }
  let optional = !!def; let type = p, name = null; const m = /^(.*?)\s*[&*]*\s*([A-Za-z_]\w*)\s*(\[\])?$/.exec(p); if (m && !/^(const|unsigned|signed|long|short|int|float|double|bool|char|void)$/.test(m[2])){ type = m[1].trim(); name = m[2]; }
  const ow = /Be::OptionalWithDefaultValue\s*<\s*([^,>]+)\s*,\s*(.+)\s*>/.exec(type); if (ow){ type = ow[1].trim(); def = ow[2].trim(); optional = true; }
  type = type.replace(/\bconst\b/g, '').replace(/[&*]/g, '').replace(/\s+/g, ' ').trim();
  return { type, name, def, optional }; }); }
function sigFromDecl(cls, fn, extraSrc){                 // {ret, params} from `Ret Fn( params ) [const];` in the class header (or the shim itself)
  const srcs = headersOf(cls); if (extraSrc) srcs.push(extraSrc);
  for (const txt of srcs){ const re = new RegExp('(?:^|[\\n;{}])[ \\t]*((?:[A-Za-z_][\\w:<>,\\s\\*&]*?))\\s+' + esc(fn) + '\\s*\\(([^;{]*?)\\)\\s*(?:const)?\\s*(?:override|final|noexcept)?\\s*(?:=\\s*0)?\\s*[;{]', 'm');
    const m = re.exec(txt); if (!m) continue; let ret = m[1].replace(/\s+/g, ' ').replace(/\b(virtual|static|inline|explicit|constexpr|const)\b/g, '').replace(/\b(public|protected|private)\s*:/g, '').trim(); if (/[{};]/.test(ret) || ret.length > 50) continue;
    return { ret, params: parseParams(m[2]), from: 'decl' }; }
  return null;
}
const PYFMT = { i: 'int', l: 'int', I: 'int', k: 'int', h: 'int', H: 'int', b: 'int', B: 'int', n: 'int', L: 'int', K: 'int', f: 'float', d: 'float', p: 'bool', s: 'str', z: 'str', u: 'str', y: 'bytes', O: 'object', S: 'str', U: 'str', c: 'char' };
function sigFromPyFn(src, fn){                           // {params} from PyArg_ParseTuple( args, "fmt", &a, &b ) inside the PyObject* function
  const i = src.search(new RegExp('PyObject\\s*\\*\\s*' + esc(fn) + '\\s*\\(')); if (i < 0) return null;
  const end = src.indexOf('\n}', i); const body = src.slice(i, end < 0 ? i + 4000 : end);   // this function only, never the next one's ParseTuple
  const m = /PyArg_ParseTuple(?:AndKeywords)?\s*\(\s*args\s*,\s*(?:kw\w*\s*,\s*)?"([^"]*)"\s*(?:,\s*(?:kwlist|kw\w*)\s*)?((?:\s*,\s*&?[^,)]+)*)\)/.exec(body);
  if (!m){ if (/PyArg_ParseTuple/.test(body)) return null;
    const d = /\b([A-Za-z_]\w*)\s*\(\s*self\s*,\s*args\b/.exec(body); if (d && d[1] !== fn) return sigFromPyFn(src, d[1]);   // thin wrapper (PySave → PythonSave( self, args, false )): parse where the args are parsed
    return { params: [], unknown: true, from: 'pyfn' }; }
  const fmt = m[1].replace(/:.*$/, '').replace(/;.*$/, ''); const vars = (m[2] || '').split(',').map(s => s.trim().replace(/^&/, '')).filter(Boolean);
  const params = []; let optional = false, vi = 0;
  for (let k = 0; k < fmt.length; k++){ const c = fmt[k]; if (c === '|'){ optional = true; continue; } if (c === '$' || c === '(' || c === ')' || c === ':' || c === ';') continue;
    if (c === 'O' && fmt[k + 1] === '!'){ vi++; k++; }
    let ty = PYFMT[c] || 'object'; if (c === 'O' && fmt[k + 1] === '&'){ k++; vi++; }
    if (c === 's' && fmt[k + 1] === '#'){ k++; } if (c === 'y' && fmt[k + 1] === '*'){ k++; }
    const v = vars[vi++] || ('arg' + params.length); params.push({ type: ty, name: v.replace(/^py/, '').replace(/^m_/, '').replace(/^\w/, ch => ch.toLowerCase()), optional }); }
  return { params, from: 'pyfn' };
}
// docstring: ":param x: …", ":type x: int", ":rtype: …" — the live module restores its signatures from exactly these lines
function docSig(doc){ if (!doc) return null; const names = [], types = {}; let m; const re = /:param\s+([A-Za-z_]\w*)\s*:/g; while ((m = re.exec(doc))) if (!names.includes(m[1])) names.push(m[1]);
  const rt = /:type\s+([A-Za-z_]\w*)\s*:\s*([^\n]+)/g; while ((m = rt.exec(doc))) types[m[1]] = m[2].trim(); const rr = /:rtype\s*:\s*([^\n]+)/.exec(doc);
  if (!names.length && !rr) return null; return { names, types, ret: rr ? rr[1].trim() : null }; }
function mergeDocSig(rec){ const d = docSig(rec.doc); if (!d) return; const s = rec.sig;
  if (!s || s.unknown){ if (d.names.length){ rec.sig = { params: d.names.map(n => ({ name: n, type: d.types[n] || 'object', optional: false })), ret: d.ret, from: 'doc' }; } else if (d.ret && !s) rec.sig = { params: [], ret: d.ret, from: 'doc' }; return; }
  if (d.names.length === s.params.length){ s.params.forEach((p, i) => { p.name = d.names[i]; if (d.types[p.name] && (!p.type || p.type === 'object')) p.type = d.types[p.name]; }); s.from += '+doc'; }
  if (!s.ret && d.ret) s.ret = d.ret; }

// ---- Python rendering
const PYVAL = t => /^bool$/.test(t) ? 'True' : /^(u?int\d*_t|int|long|unsigned|size_t|uint\d+|int\d+|short|char|unsigned int)$/.test(t) ? '0' : /^(float|double)$/.test(t) ? '1.0' : /string|char|BlueSharedString|str$/i.test(t) ? "'text'" : null;
const enumByCpp = {};   // C++ enum type → registered Python name (filled after the scan)
function pyType(t){ if (!t) return t; t = t.replace(/[*&]/g, '').replace(/\bconst\b/g, '').trim(); if (/^(char|wchar_t|std::string|std::wstring|BlueSharedString|BlueString|str)$/.test(t)) return 'str'; if (/^(u?int\d*_t|int|long|unsigned( int| long)?|size_t|uint\d+|int\d+|short|unsigned short)$/.test(t)) return 'int'; if (/^(float|double)$/.test(t)) return 'float'; if (t === 'BluePy' || t === 'PyObject') return 'object'; if (enumByCpp[t]) return 'trinity.' + enumByCpp[t]; return t.replace(/Ptr$/, ''); }
function pyDefault(p){ if (!p.def) return null; const en = enumByCpp[(p.type || '').replace(/[*&]/g, '').trim()]; if (en) return p.def.replace(/\b([A-Z][A-Z0-9_]+)\b/g, (m, v) => enumRef(en, v)); if (/^(true|false)$/.test(p.def)) return p.def === 'true' ? 'True' : 'False'; if (/^nullptr|NULL$/.test(p.def)) return 'None'; if (/^[-\d.]+f?$/.test(p.def)) return p.def.replace(/f$/, ''); return p.def; }
function argList(params){ return params.map(p => (p.optional ? '[' : '') + (p.name || pyType(p.type).replace(/[.:]+/g, '_').toLowerCase()) + (p.optional ? ']' : '')).join(', ').replace(/\], \[/g, ', '); }
function typeNote(params){ const t = params.filter(p => p.type && p.name).map(p => p.name + ': ' + pyType(p.type) + (p.def ? ' = ' + pyDefault(p) : '')); return t.length ? '  # ' + t.join(', ') : ''; }
function snippetFor(recv, name, sig){ if (!sig || sig.unknown) return recv + '.' + name + '(...)' + (sig && sig.unknown ? '  # arguments not derivable from the binding' : '  # signature not found in the class header'); const call = recv + '.' + name + '(' + argList(sig.params) + ')';
  const r = sig.ret && !/^void\b/.test(sig.ret) ? pyType(sig.ret) : null; return (r ? 'result = ' : '') + call + typeNote(sig.params) + (r ? '  → ' + r : ''); }
// a runnable example: imports, how to get the receiver, one line per argument, the call, and what comes back — every line is
// valid Python; a value that cannot be derived becomes None with a TODO comment rather than a placeholder
const implementers = {};   // interface / abstract class → concrete exposed classes that map it or chain to it (filled after the scan)
const MATH = { Vector3: '(0.0, 0.0, 0.0)', Vector4: '(0.0, 0.0, 0.0, 1.0)', Quaternion: '(0.0, 0.0, 0.0, 1.0)', Color: '(1.0, 1.0, 1.0, 1.0)', Vector2: '(0.0, 0.0)', 'Be::Time': '0', Matrix: '((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0), (0.0, 0.0, 0.0, 1.0))' };
// a value as Python spells it: trinity.<Enum>.<VALUE> for an enum object, trinity.<VALUE> for an enum registered values-on-module
const enumValuesOnly = new Set();   // filled once the enums are scanned
const enumRef = (en, v) => enumValuesOnly.has(en) ? 'trinity.' + v : 'trinity.' + en + '.' + v;
function enumFirst(en){ const v = enumValues[en] || []; return v.length ? enumRef(en, v[0]) : null; }
function concreteFor(cls, classes, singletons){ cls = String(cls || '').replace(/Ptr$/, '').replace(/\|\s*None$/, '').trim(); if (singletons[cls]) return { code: 'trinity.' + singletons[cls], note: 'the ' + cls + ' singleton' }; const c = classes[cls];
  if (c && c.construct === 'concrete') return { code: 'trinity.' + cls + '()', note: null };
  const imps = implementers[cls] || []; if (imps.length) return { code: 'trinity.' + imps[0] + '()', note: 'a concrete ' + cls + (imps.length > 1 ? '; also ' + imps.slice(1, 4).join(', ') + (imps.length > 4 ? ' and ' + (imps.length - 4) + ' more' : '') : '') };
  return null; }
// Python types the generated module stub reports for attributes (":type : (float, float, float)" …) — used when the header gives none
const stubTypes = {}, stubEnumValues = {};   // the stub is CRLF; enum classes list their values as `NAME = n`
if (STUB && fs.existsSync(STUB)){ let cur = null, attr = null; fs.readFileSync(STUB, 'utf8').split(/\r?\n/).forEach(l => { let m = /^class ([A-Za-z0-9_]+)\(/.exec(l); if (m){ cur = m[1]; stubTypes[cur] = {}; stubEnumValues[cur] = []; attr = null; return; } if (!cur) return;
  m = /^    ([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(-?\d+)?/.exec(l); if (m){ attr = m[1]; if (m[2] !== undefined && /^[A-Z0-9_]+$/.test(m[1])) stubEnumValues[cur].push(m[1]); return; }
  m = /^\s*(?:"""|''')?\s*:type\s*:\s*([^"']+?)\s*(?:"""|''')?\s*$/.exec(l); if (m && attr){ stubTypes[cur][attr] = m[1].trim(); attr = null; } }); }
function stubTypeOf(cls, attr, classes){ let c = cls, n = 0; const seen = new Set(); while (c && !seen.has(c) && n++ < 14){ seen.add(c); const t = (stubTypes[c] || {})[attr]; if (t) return t; const k = classes[c]; if (!k) break; for (const i of k.interfaces){ const ti = (stubTypes[i] || {})[attr]; if (ti) return ti; } c = k.chainTo; } return ''; }
function valueFor(p, classes, singletons){ let t = (p.type || '').replace(/[*&]/g, '').replace(/\bconst\b/g, '').trim(); const v = PYVAL(t); if (v) return [v, null];
  if (/^tuple\[float\]$/.test(t)) return [/rotation|quaternion|orientation/i.test(p.name || '') ? '(0.0, 0.0, 0.0, 1.0)' : '(0.0, 0.0, 0.0)', 'a tuple of floats'];
  if (/^(std::vector<|P[A-Z]\w*Vector$|list\[|sequence\[|tuple\[)/.test(t) || /Vector$/.test(t) && /^P/.test(t)) return ['[]', 'a list of ' + t.replace(/^std::vector<|>$/g, '').replace(/^P|Vector$/g, '')];
  if (/Callback|callable/i.test(t)) return ['lambda *args: None', 'any Python callable'];
  t = t.replace(/Ptr$/, '').replace(/^const /, '');
  if (MATH[t]) return [MATH[t], t]; if (/^\(float, float, float\)/.test(t)) return ['(0.0, 0.0, 0.0)', null]; if (/^\(float, float, float, float\)/.test(t)) return ['(0.0, 0.0, 0.0, 1.0)', null]; if (/^\(\(float/.test(t)) return [MATH.Matrix, null];
  if (/^(basestring|str|string|unicode)$/.test(t)) return ["'name'", null]; if (/^(int|long)$/.test(t)) return ['0', null]; if (t === 'float') return ['1.0', null]; if (t === 'bool') return ['True', null]; if (/^Optional\[/.test(t)) return ['None', null];
  const en = enumByCpp[t] || enumByCpp[t.replace(/::(Type|Enum)$/, '')] || enumByCpp[t.replace(/^.*::/, '')]; if (en){ const ev = enumFirst(en); if (ev) return [ev, null]; }
  if (!t) return ['None', 'TODO: the value this attribute expects'];
  const tt = t.replace(/\|\s*None$/, '').trim(); const cf = concreteFor(tt, classes, singletons); if (cf) return [cf.code, cf.note];
  if (/\|\s*None$/.test(t) || p.optional) return ['None', null];
  return ['None', 'TODO: pass ' + (/^(object|Any|BluePy|PyObject|IRoot)$/.test(t) ? 'the object this expects' : 'a ' + pyType(t))]; }
function exampleFor(recv, name, sig, cls, classes, singletons){ const L = ['import trinity'];
  if (cls){ const cf = concreteFor(cls, classes, singletons); if (cf) L.push('obj = ' + cf.code + (cf.note ? '  # ' + cf.note : '  # or an existing instance')); else L.push('obj = None  # TODO: an existing ' + cls + ' (see Usage above)'); }
  if (!sig || sig.unknown){ L.push(recv + '.' + name + '()  # TODO: arguments unknown — ' + (sig && sig.unknown ? 'not derivable from the binding' : 'no declaration found') + '; see the uses below'); return L.join('\n'); }
  const names = [];
  sig.params.forEach((p, i) => { const n = p.name || ('arg' + i); names.push(p.optional ? null : n); if (p.optional) return; const [val, note] = valueFor(p, classes, singletons); L.push(n + ' = ' + val + (note ? '  # ' + note : '')); });
  const r = sig.ret && !/^void\b/.test(sig.ret) ? pyType(sig.ret) : null;
  L.push((r ? 'result = ' : '') + recv + '.' + name + '(' + names.filter(Boolean).join(', ') + ')' + (sig.params.some(p => p.optional) ? '  # optional: ' + sig.params.filter(p => p.optional).map(p => p.name + (p.def ? ' = ' + pyDefault(p) : '')).join(', ') : ''));
  if (r) L.push('print(result)  # ' + r);
  return L.join('\n'); }
// last resort for a wrapped method whose declaration is in none of the expected headers: any tracked header that declares it
const allHeaders = files.filter(f => /\.(h|hpp)$/i.test(f));
// only headers next to the class's own files: a same-named function of an unrelated class elsewhere must not supply the signature
function sigAnywhere(fn, nearFile){ const dir = nearFile ? path.posix.dirname(nearFile.replace(/\\/g, '/')) : null; for (const h of allHeaders){ if (dir && !h.startsWith(dir + '/')) continue; const txt = hdrCache[h] = hdrCache[h] !== undefined ? hdrCache[h] : blankComments(fs.readFileSync(path.join(ROOT, h), 'utf8')); if (!txt.includes(fn + '(') && !txt.includes(fn + ' (')) continue; const s = sigFromDecl('', fn, txt); if (s){ s.file = h; return s; } } return null; }

// ---- local helper macros of a shim: expand invocations textually (#param stringizes, ## pastes), drop the template block
// The preprocessor condition every line of a file sits under: the active branch of each enclosing #if / #ifdef / #ifndef /
// #elif / #else, outermost first, joined with ' && ' (an #else branch is the negation of the branches before it). A guard
// around a whole shim (BLUE_WITH_PYTHON) is left out: it holds wherever the module exists at all.
const WHOLE_FILE_GUARDS = /^(BLUE_WITH_PYTHON)$/;
function condLines(text){ const out = [''], stack = [];
  text.split('\n').forEach(l => { const m = /^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b\s*(.*?)\s*$/.exec(l);
    if (m){ const k = m[1], e = m[2].replace(/\s+/g, ' ');
      if (k === 'if') stack.push({ seen: [e], cur: e }); else if (k === 'ifdef') stack.push({ seen: [e], cur: e }); else if (k === 'ifndef') stack.push({ seen: ['!' + e], cur: '!' + e });
      else if (k === 'elif' && stack.length){ const t = stack[stack.length - 1]; t.seen.push(e); t.cur = e; }
      else if (k === 'else' && stack.length){ const t = stack[stack.length - 1]; t.cur = t.seen.length === 1 ? (/^!/.test(t.seen[0]) ? t.seen[0].slice(1) : '!(' + t.seen[0] + ')') : '!(' + t.seen.join(' || ') + ')'; }
      else if (k === 'endif') stack.pop(); }
    out.push(stack.map(t => t.cur).filter(c => !WHOLE_FILE_GUARDS.test(c)).join(' && ')); });
  return out; }
function expandLocalMacros(src){
  const defs = []; const re = /^[ \t]*#[ \t]*define[ \t]+([A-Za-z_][A-Za-z0-9_]*)\(([^)]*)\)/gm; let m;
  while ((m = re.exec(src))){ let k = m.index + m[0].length, body = ''; for (;;){ const nl = src.indexOf('\n', k); const line = src.slice(k, nl < 0 ? src.length : nl); const cont = /\\\s*$/.test(line); body += line.replace(/\\\s*$/, '') + '\n'; if (!cont || nl < 0) break; k = nl + 1; }
    if (/EXPOSURE_BEGIN|MAP_[A-Z_]+\s*\(/.test(body)) defs.push({ name: m[1], params: m[2].split(',').map(s => s.trim()).filter(Boolean), body, at: m.index, end: k }); }
  if (!defs.length) return src;
  let out = src; defs.forEach(d => { const inv = new RegExp('(^|[^A-Za-z0-9_#])' + d.name + '\\s*\\(', 'g'); let r, pieces = [], last = 0;
    while ((r = inv.exec(out))){ const call = readCall(out, r.index + r[0].length - 1); if (!call) continue; if (r.index >= d.at && r.index < d.end) continue;
      let exp = d.body; d.params.forEach((p, i) => { const a = call.args[i] || ''; exp = exp.replace(new RegExp('#' + p + '\\b', 'g'), () => '"' + a.replace(/"/g, '\\"') + '"').replace(new RegExp('\\b' + p + '\\b', 'g'), () => a); });
      exp = exp.replace(/\s*##\s*/g, '');
      pieces.push(out.slice(last, r.index + r[1].length), '\n' + exp); last = call.end; inv.lastIndex = call.end; }
    pieces.push(out.slice(last)); out = pieces.join(''); });
  // the template bodies themselves must not be scanned (their class / attribute names are the macro parameters): blank every
  // #define line and its backslash-continued lines (line-based, so CRLF files work too)
  const L = out.split('\n'); let inDef = false;
  for (let i = 0; i < L.length; i++){ const cont = inDef; if (/^[ \t]*#[ \t]*define\b/.test(L[i]) || cont){ inDef = /\\\s*$/.test(L[i]); L[i] = L[i].replace(/[^\r]/g, ' '); } }
  return L.join('\n');
}

// ---- attribute names taken from a chooser table at runtime: MAP_ATTRIBUTE( XChooser[TYPE_Y].mKey, … ) → the label of that
//      entry in `Be::VarChooser XChooser[] = { { "Label", BeCast( Class::TYPE_Y ), "doc" }, … }` (defined in the shim or a header)
const chooserCache = {};
function chooserTables(src){ const t = {}; const re = /Be::VarChooser\s+([A-Za-z_]\w*)\s*\[\s*\]\s*=\s*\{/g; let m;
  while ((m = re.exec(src))){ const call = readCall(src.replace(/\{/g, '(').replace(/\}/g, ')'), m.index + m[0].length - 1); if (!call) continue; const body = src.slice(m.index + m[0].length - 1, m.index + m[0].length - 1 + (call.end - (m.index + m[0].length - 1)));
    const entries = {}; const er = /\{\s*"([^"]*)"\s*,\s*(?:BeCast\s*\(\s*)?(?:[\w:]+::)?([A-Za-z_]\w*)/g; let e; while ((e = er.exec(body))) entries[e[2]] = e[1]; t[m[1]] = entries; }
  return t; }
function chooserName(expr, src, cls){ const m = /([A-Za-z_]\w*Chooser)\s*\[\s*(?:[\w:]+::)?([A-Za-z_]\w*)\s*\]\s*\.mKey/.exec(expr); if (!m) return null;
  const srcs = [src].concat(headersOf(cls)); for (const s of srcs){ const t = chooserTables(s); if (t[m[1]] && t[m[1]][m[2]]) return t[m[1]][m[2]]; }
  for (const f of files){ if (!/\.(cpp|h)$/i.test(f)) continue; const txt = fs.readFileSync(path.join(ROOT, f), 'utf8'); if (!txt.includes(m[1] + '[]')) continue; const t = chooserTables(txt); if (t[m[1]] && t[m[1]][m[2]]) return t[m[1]][m[2]]; }
  return null; }

// ---- scan
const classes = {}, functions = [], enums = [], exceptions = [], interfaces = new Set(); let blocks = 0;
const MACROS = /\b(EXPOSURE_BEGIN|EXPOSURE_END|EXPOSURE_CHAINTO|MAP_ATTRIBUTE_WITH_CHOOSER|MAP_ATTRIBUTE_AS_CUSTOM_BINARY_BLOCK|MAP_ATTRIBUTE|MAP_INTERFACE|MAP_METHOD_AND_WRAP_OPTIONAL_ARGS|MAP_METHOD_AND_WRAP|MAP_METHOD_AS_METHOD|MAP_METHOD|MAP_PROPERTY_READONLY|MAP_PROPERTY_PERSISTED|MAP_PROPERTY|MAP_FUNCTION_AND_WRAP|MAP_FUNCTION|MAP_SCREENSIZE|MAP_ICACHEABLE_METHODS|BLUE_REGISTER_ENUM_EX|BLUE_REGISTER_ENUM|BLUE_DEFINE_INTERFACE|BLUE_DEFINE_ABSTRACT|BLUE_DEFINE_NONEXPOSED|BLUE_DEFINE_EXCEPTION|BLUE_DEFINE)\s*\(/g;
const defineKind = {};
for (const f of files){ if (!/\.cpp$/i.test(f)) continue;
  const raw = fs.readFileSync(path.join(ROOT, f), 'utf8'); if (!/EXPOSURE_BEGIN|MAP_FUNCTION|BLUE_REGISTER_ENUM|BLUE_DEFINE_INTERFACE|BLUE_DEFINE_EXCEPTION/.test(raw)) continue;
  const src = expandLocalMacros(blankComments(raw)); const condAt = condLines(src); const sub = classify(f); let cur = null, m;
  MACROS.lastIndex = 0;
  while ((m = MACROS.exec(src))){ const name = m[1]; const call = readCall(src, m.index + m[0].length - 1); if (!call) continue; const a = call.args; MACROS.lastIndex = call.end;
    const line = src.slice(0, m.index).split('\n').length; const cond = condAt[line] || undefined;   // the #if it is exposed under, if any
    switch (name){
      case 'EXPOSURE_BEGIN': { const cls = a[0]; if (!/^[A-Za-z][A-Za-z0-9_]*$/.test(cls) || /^_/.test(cls)){ cur = null; break; }
        blocks++; cur = classes[cls] = classes[cls] || { name: cls, sub, file: f, line, cond, doc: '', interfaces: [], chainTo: null, attributes: [], properties: [], methods: [], other: [] };
        if (!cur.doc && strArg(a[1])) cur.doc = strArg(a[1]); break; }
      case 'EXPOSURE_END': cur = null; break;
      case 'EXPOSURE_CHAINTO': if (cur) cur.chainTo = a[0]; cur = null; break;
      case 'MAP_INTERFACE': if (cur) cur.interfaces.push(a[0]); interfaces.add(a[0]); break;
      case 'MAP_ATTRIBUTE': case 'MAP_ATTRIBUTE_WITH_CHOOSER': case 'MAP_ATTRIBUTE_AS_CUSTOM_BINARY_BLOCK': if (cur){ const an = strArg(a[0]) || chooserName(a[0], src, cur.name) || a[0]; if (cur.attributes.some(x => x.name === an)) break;
        cur.attributes.push({ name: an, member: a[1], type: memberType(cur.name, a[1]), doc: strArg(a[2]) || '', flags: flagsOf(a[3]), chooser: name === 'MAP_ATTRIBUTE_WITH_CHOOSER' ? a[4] : undefined, line, cond }); } break;
      case 'MAP_PROPERTY': case 'MAP_PROPERTY_PERSISTED': if (cur){ const g = sigFromDecl(cur.name, a[1], src); cur.properties.push({ name: strArg(a[0]) || a[0], getter: a[1], setter: a[2], doc: strArg(a[3]) || '', readonly: false, line, cond, cppType: g ? g.ret : null }); } break;
      case 'MAP_PROPERTY_READONLY': if (cur){ const g = sigFromDecl(cur.name, a[1], src); cur.properties.push({ name: strArg(a[0]) || a[0], getter: a[1], doc: strArg(a[2]) || '', readonly: true, line, cond, cppType: g ? g.ret : null }); } break;
      case 'MAP_METHOD': case 'MAP_METHOD_AND_WRAP': case 'MAP_METHOD_AS_METHOD': case 'MAP_METHOD_AND_WRAP_OPTIONAL_ARGS': if (cur){ const wrapped = name !== 'MAP_METHOD' && name !== 'MAP_METHOD_AS_METHOD'; const mn = strArg(a[0]) || a[0]; const o = name === 'MAP_METHOD_AND_WRAP_OPTIONAL_ARGS' ? (+a[2] || 0) : 0; const doc = strArg(name === 'MAP_METHOD_AND_WRAP_OPTIONAL_ARGS' ? a[3] : a[2]) || '';
        const sig = wrapped ? sigFromDecl(cur.name, a[1], src) : sigFromPyFn(src, a[1]); if (sig && o) sig.params.slice(-o).forEach(p => p.optional = true);
        cur.methods.push({ name: mn, func: a[1], optional: o, doc, kind: wrapped ? 'wrapped' : 'raw', line, cond, sig }); } break;
      case 'MAP_FUNCTION': case 'MAP_FUNCTION_AND_WRAP': { const wrapped = name === 'MAP_FUNCTION_AND_WRAP'; const sig = wrapped ? sigFromDecl('', a[1], src) : sigFromPyFn(src, a[1]);
        functions.push({ name: strArg(a[0]) || a[0], func: a[1], doc: strArg(a[2]) || '', sub, file: f, line, cond, kind: wrapped ? 'wrapped' : 'raw', sig }); break; }
      case 'MAP_SCREENSIZE': case 'MAP_ICACHEABLE_METHODS': if (cur) cur.other.push(name); break;
      // how Python reaches the values (carbon-blueexposure BlueRegistration.h / BlueRegistrationPython.cpp): plain BLUE_REGISTER_ENUM is
      // ENUM_REG_VALUES_ON_MODULE — every value becomes a module constant, trinity.RJ_DONE, and there is no trinity.RENDERJOB_STATUS;
      // ENUM_REG_ENUM_OBJECT_ON_MODULE (the _EX option almost all enums use) puts an enum object on the module, trinity.Tr2PickType.PICK_TYPE_PICKING
      case 'BLUE_REGISTER_ENUM_EX': case 'BLUE_REGISTER_ENUM': { const opts = name === 'BLUE_REGISTER_ENUM' ? 'ENUM_REG_VALUES_ON_MODULE' : (a[3] || '');
        enums.push({ name: strArg(a[0]) || a[0], type: a[1], chooser: a[2] && /Chooser$/.test(a[2]) ? a[2] : null, onModule: /VALUES_ON_MODULE/.test(opts), asObject: /ENUM_OBJECT_ON_MODULE/.test(opts), sub, file: f, line, cond, src }); break; }
      case 'BLUE_DEFINE_EXCEPTION': exceptions.push({ name: a[0], base: a[1], sub, file: f, line }); break;
      case 'BLUE_DEFINE_INTERFACE': interfaces.add(a[0]); defineKind[a[0]] = 'interface'; break;
      case 'BLUE_DEFINE': defineKind[a[0]] = defineKind[a[0]] || 'concrete'; break;
      case 'BLUE_DEFINE_ABSTRACT': defineKind[a[0]] = 'abstract'; break;
      case 'BLUE_DEFINE_NONEXPOSED': defineKind[a[0]] = 'nonexposed'; break;
    } }
}
enums.forEach(e => { const t = (e.type || '').replace(/::Type$/, '').replace(/::Enum$/, '').trim(); if (!/^(u?int\d*_t|int|long|unsigned|short|bool|float|double|char|Type|Enum)$/.test(t)) enumByCpp[t] = e.name; enumByCpp[e.name] = e.name; });   // a primitive-typed registration must not turn every int attribute into that enum
// a flags typedef is often the plural of the enum it holds (Tr2PickTypes ↔ Tr2PickType)
Object.keys(enumByCpp).forEach(k => { if (!enumByCpp[k + 's']) enumByCpp[k + 's'] = enumByCpp[k]; });
// enum values (the Python attribute names are the C++ enumerators, e.g. trinity.Tr2PickType.PICK_TYPE_PICKING) from the chooser table
const enumValues = {};
enums.forEach(e => { e.values = []; if (!e.chooser) return; let t = chooserTables(e.src)[e.chooser];
  if (!t) for (const f of files){ if (!/\.(cpp|h)$/i.test(f)) continue; const txt = fs.readFileSync(path.join(ROOT, f), 'utf8'); if (!txt.includes(e.chooser + '[]')) continue; t = chooserTables(txt)[e.chooser]; if (t) break; }
  if (t){ e.values = Object.values(t); e.enumerators = Object.keys(t); }   // the Python attribute names are the chooser LABELS ("CPU_READ"), not the C++ enumerators (USAGE_CPU_READ)
  if (!e.values.length && stubEnumValues[e.name]) e.values = stubEnumValues[e.name].slice();   // no chooser table: the stub lists the values
  enumValues[e.name] = e.values; delete e.src; });
enums.forEach(e => { delete e.src; if (e.onModule && !e.asObject) enumValuesOnly.add(e.name); });

// ---- the Python package around the module: singletons + helpers (from the workspace)
const singletons = {}, helpers = [], jobMethods = new Set();
if (WORKSPACE){ const pk = path.join(WORKSPACE, 'packages/trinity');
  const rd = f => { try { return fs.readFileSync(path.join(pk, f), 'utf8'); } catch (e) { return ''; } };
  rd('_singletons.py').split('\n').forEach((l, i) => { const m = /^(\w+)\s*=\s*.*CreateInstance\(\s*"trinity\.(\w+)"\s*\)/.exec(l); if (m){ singletons[m[2]] = m[1]; helpers.push({ name: m[1], kind: 'singleton', cls: m[2], doc: 'The ' + m[2] + ' instance the package creates at import; use it instead of constructing one.', file: 'packages/trinity/_singletons.py', line: i + 1 }); } });
  const alias = /^(\w+)\s*=\s*(\w+)\s*$/; rd('_singletons.py').split('\n').forEach((l, i) => { const m = alias.exec(l); if (m && helpers.some(h => h.name === m[2])) helpers.push({ name: m[1], kind: 'singleton', cls: helpers.find(h => h.name === m[2]).cls, doc: 'Alias of trinity.' + m[2] + '.', file: 'packages/trinity/_singletons.py', line: i + 1 }); });
  // Python-side singletons of the package (renderJobs = renderjobs.RenderJobs(), graphs = GraphManager.GraphManager())
  rd('_singletons.py').split('\n').forEach((l, i) => { const m = /^(\w+)\s*=\s*(\w+)\.(\w+)\(\)\s*$/.exec(l); if (m && !helpers.some(h => h.name === m[1])) helpers.push({ name: m[1], kind: 'singleton', cls: null, pyClass: m[2] + '.' + m[3], doc: 'A ' + m[3] + ' instance (Python class in packages/trinity/' + m[2] + '.py) the package creates at import.', file: 'packages/trinity/_singletons.py', line: i + 1 }); });
  // methods of the Python RenderJob wrapper (packages/trinity/renderJob.py: ScheduleRecurring, Clear, RenderScene …) — callable on what trinity.CreateRenderJob returns
  // … plus the scene render job classes (sceneRenderJobBase.py / sceneRenderJobSpace.py: GetSwapChain, SetActiveCamera, Enable …; what
  // sm.GetService('sceneManager').GetFisRenderJob() and trinity.renderJobs.FindByName('TrinityRenderWindow') return) and the renderJobs
  // wrapper itself (renderjobs.py: FindByName, FindScenes …)
  ['renderJob.py', 'sceneRenderJobBase.py', 'sceneRenderJobSpace.py', 'renderjobs.py'].forEach(f => rd(f).split('\n').forEach(l => { const m = /^\s+def ([A-Za-z]\w*)\(self/.exec(l); if (m) jobMethods.add(m[1]); }));
  // module-level instances the native module itself exposes (the stub lists them as `name = Class()`: settings, fontMan, textureAtlasMan)
  if (STUB && fs.existsSync(STUB)) fs.readFileSync(STUB, 'utf8').split(/\r?\n/).forEach((l, i) => { const m = /^([a-z]\w*)\s*=\s*([A-Z]\w*)\(\)\s*$/.exec(l); if (m && classes[m[2]] && !singletons[m[2]]){ singletons[m[2]] = m[1]; helpers.push({ name: m[1], kind: 'singleton', cls: m[2], doc: 'The ' + m[2] + ' instance the native module exposes; use it instead of constructing one.', file: 'trinity module (see the generated stub)', line: i + 1 }); } });
  ['__init__.py', '_trinity.py', 'renderJobUtils.py', 'renderJob.py'].forEach(f => { const lines = rd(f).split('\n'); lines.forEach((l, i) => { const m = /^def ([A-Za-z]\w*)\(([^)]*)\)/.exec(l); if (!m) return; let doc = ''; for (let k = i + 1; k < Math.min(lines.length, i + 4); k++){ const s = lines[k].trim(); const d = /^[rb]?("""|''')(.*)$/.exec(s); if (d){ doc = d[2].replace(/("""|''').*$/, '').trim(); if (!doc){ const nx = (lines[k + 1] || '').trim().replace(/("""|''').*$/, ''); doc = nx; } break; } if (s && !s.startsWith('#')) break; }
    const args = m[2].split(',').map(s => s.trim()).filter(Boolean).map(s => { const eq = s.indexOf('='); return { name: eq >= 0 ? s.slice(0, eq).trim() : s, def: eq >= 0 ? s.slice(eq + 1).trim() : null }; });
    const L = ['import trinity']; args.filter(a => !a.def && !/^\*/.test(a.name)).forEach(a => { L.push(a.name + ' = ' + (/path|file|res/i.test(a.name) ? "'res:/path/to/file.red'" : /name|text|title|marker/i.test(a.name) ? "'name'" : /enable|flag/i.test(a.name) ? 'True' : /^(x|y|width|height|index|count)$/i.test(a.name) ? '0' : /color/i.test(a.name) ? '0xFF00FF00' : 'None  # TODO: the ' + a.name)); });
    const returns = /^(Load|LoadUrgent|GetResourceUrgent|CreateRenderJob|CreateDebugRenderJob|CreateBinding|CreatePythonBinding|GetEnumValueName|GetEnumValueNameAsBitMask|IsFpsEnabled)$/.test(m[1]);
    L.push((returns ? 'result = ' : '') + 'trinity.' + m[1] + '(' + args.filter(a => !a.def && !/^\*/.test(a.name)).map(a => a.name).join(', ') + ')' + (args.some(a => a.def) ? '  # optional: ' + args.filter(a => a.def).map(a => a.name + ' = ' + a.def).join(', ') : ''));
    helpers.push({ name: m[1], kind: 'function', args: m[2].replace(/\s+/g, ' '), doc, file: 'packages/trinity/' + f, line: i + 1, snippet: L.join('\n') }); }); });
}

// ---- post-passes (in this order): construct kinds → usages → implementers → signatures (base classes, interfaces, any header,
//      docstrings) → snippets and examples
Object.values(classes).forEach(c => { c.construct = defineKind[c.name] || 'unknown'; c.singleton = singletons[c.name] || null; });
// call sites per game: every entry's `usage` is { <game>: { n, files, refs … } | null }
const usageByGame = {}; GAMES.forEach(g => { try { usageByGame[g.id] = JSON.parse(fs.readFileSync(g.usages, 'utf8')); } catch (e) { console.error(g.label + ': no ' + path.basename(g.usages) + ' (run scan-usages.js ' + g.workspace + ' --game=' + g.id + ')'); } });
const usage = usageByGame[BASE && BASE.id] || null;
const perGameUse = (kind, name) => { const o = {}; let any = false; for (const id in usageByGame){ const u = (usageByGame[id][kind] || {})[name] || null; o[id] = u; if (u) any = true; } return any ? o : null; };
Object.values(classes).forEach(c => { c.usage = perGameUse('classes', c.name); c.methods.forEach(m => { m.usage = perGameUse('methods', m.name); }); c.attributes.concat(c.properties).forEach(a => { a.usage = perGameUse('attributes', a.name); }); });
functions.forEach(f => { f.usage = perGameUse('functions', f.name); }); helpers.forEach(h => { h.usage = perGameUse('helpers', h.name); });
const baseUse = x => (x && BASE && x[BASE.id]) || null;
// implementers: a concrete class "is" every interface it maps and every class its exposure chains to; most-used first
Object.values(classes).forEach(c => { if (c.construct !== 'concrete' || c.singleton) return; const isA = new Set(c.interfaces); let p = c.chainTo, n = 0; while (p && n++ < 12){ isA.add(p); (classes[p] || { interfaces: [] }).interfaces.forEach(i => isA.add(i)); p = (classes[p] || {}).chainTo; }
  isA.forEach(i => { if (i !== c.name) (implementers[i] = implementers[i] || []).push(c.name); }); });
Object.keys(implementers).forEach(i => implementers[i].sort((a, b) => ((baseUse(classes[b].usage) || {}).files || 0) - ((baseUse(classes[a].usage) || {}).files || 0) || (a < b ? -1 : 1)));
Object.values(classes).forEach(c => { c.methods.forEach(m => { if (m.sig || m.kind !== 'wrapped') return; const tried = new Set([c.name]); const cands = []; let p = c.chainTo; while (p && !tried.has(p) && cands.length < 10){ cands.push(p); tried.add(p); p = (classes[p] || {}).chainTo; } c.interfaces.forEach(i => { if (!tried.has(i)){ cands.push(i); tried.add(i); } });
  for (const cls of cands){ const sig = sigFromDecl(cls, m.func, null); if (sig){ m.sig = sig; m.sigFrom = cls; break; } }
  if (!m.sig){ const s = sigAnywhere(m.func, c.file); if (s){ m.sig = s; m.sigFrom = path.basename(s.file).replace(/\.[^.]+$/, ''); } }
  if (m.sig && m.optional) m.sig.params.slice(-m.optional).forEach(q => q.optional = true); }); });
Object.values(classes).forEach(c => {
  c.methods.forEach(m => { mergeDocSig(m); m.snippet = snippetFor('obj', m.name, m.sig); m.example = exampleFor('obj', m.name, m.sig, c.name, classes, singletons); });
  const st = n => stubTypeOf(c.name, n, classes);
  c.attributes.forEach(a => { const t = a.type || ''; const tt = t.replace(/[*&]/g, '').trim(); const en = enumByCpp[tt]; a.pyType = en ? (enumValuesOnly.has(en) ? 'int (' + en + ' values, trinity.<VALUE>)' : 'trinity.' + en) : (t ? pyType(t) : (st(a.name) || ''));
    const [val, note] = valueFor({ type: t || st(a.name) || '', name: a.name }, classes, singletons);
    a.snippet = 'value = obj.' + a.name + (a.flags.includes('WRITE') ? '\nobj.' + a.name + ' = ' + val + (note ? '  # ' + note : '') : '  # read-only'); });
  c.properties.forEach(p => { p.type = p.cppType ? pyType(p.cppType) : (st(p.name) || null); const [val, note] = valueFor({ type: p.cppType || st(p.name) || '' }, classes, singletons);
    p.snippet = 'value = obj.' + p.name + (p.readonly ? (p.type ? '  # ' + p.type : '') : '\nobj.' + p.name + ' = ' + val + (note ? '  # ' + note : '')); });
  const cf = concreteFor(c.name, classes, singletons);
  const get = c.singleton ? 'obj = trinity.' + c.singleton + '  # the singleton the trinity package creates at import' : c.construct === 'concrete' ? 'obj = trinity.' + c.name + '()' : cf ? 'obj = ' + cf.code + '  # ' + (c.construct === 'interface' ? 'an interface: ' : 'abstract: ') + cf.note : 'obj = None  # TODO: an existing ' + c.name + ' obtained from another object';
  c.snippet = 'import trinity\n' + get + (c.attributes.some(a => a.flags.includes('PERSIST')) && !c.singleton ? "\n# a saved instance loads from a .red file:\n# obj = blue.resMan.LoadObject('res:/path/to/file.red')" : ''); });
functions.forEach(f => { mergeDocSig(f); f.snippet = snippetFor('trinity', f.name, f.sig); f.example = exampleFor('trinity', f.name, f.sig, null, classes, singletons); });

// ---- hand-written examples (tools/pyapi/examples/<Subsystem>.json, written per subsystem against this data; see UPDATING.md):
//      they replace the generated call shapes; what stays generated is labelled as a call shape on the page
const EXDIR = path.join(__dirname, 'examples'); let handCount = 0, nullCount = 0;
// an entry's example is one string, or a list of { title, code } when the same call is set up differently (client vs Graphite console,
// a flag that changes what the call does); the page shows one block per item, `examples` carries the list, `example` the first code
const exList = x => Array.isArray(x) ? x.map(e => ({ title: e.title || '', code: e.code })) : [{ title: '', code: x }];
const setEx = (t, x, field) => { t.examples = exList(x); t[field] = t.examples[0].code; t.exampleKind = 'hand'; handCount++; };
Object.values(classes).forEach(c => { c.exampleKind = 'shape'; c.methods.forEach(m => { m.exampleKind = 'shape'; }); });
functions.forEach(f => { f.exampleKind = 'shape'; }); helpers.forEach(h => { h.exampleKind = h.snippet ? 'shape' : 'none'; });
if (fs.existsSync(EXDIR)) fs.readdirSync(EXDIR).filter(f => f.endsWith('.json') && f !== '_games.json' /* the per-game config, not examples */).forEach(f => { let o; try { o = JSON.parse(fs.readFileSync(path.join(EXDIR, f), 'utf8')); } catch (e) { console.error('examples/' + f + ': ' + e.message); return; }
  (o.classes || []).forEach(ec => { const c = classes[ec.name]; if (!c) return; if (ec.usage) setEx(c, ec.usage, 'snippet');
    const ms = Object.fromEntries((ec.methods || []).map(m => [m.name, m])); c.methods.forEach(m => { const x = ms[m.name]; if (!x) return; if (x.example) setEx(m, x.example, 'example'); else { m.exampleKind = 'none'; m.why = x.why || ''; nullCount++; } });
    const as = Object.fromEntries((ec.attributes || []).map(a => [a.name, a])); c.attributes.concat(c.properties).forEach(a => { const x = as[a.name]; if (x && x.example) setEx(a, x.example, 'snippet'); }); });
  const fm = Object.fromEntries((o.functions || []).map(x => [x.name, x])); functions.forEach(fn => { const x = fm[fn.name]; if (!x) return; if (x.example) setEx(fn, x.example, 'example'); else { fn.exampleKind = 'none'; fn.why = x.why || ''; nullCount++; } });
  const hm = Object.fromEntries((o.helpers || []).map(x => [x.name, x])); helpers.forEach(h => { const x = hm[h.name]; if (!x) return; if (x.example) setEx(h, x.example, 'snippet'); else { h.exampleKind = 'none'; h.why = x.why || ''; nullCount++; } }); });
console.log('hand-written examples: ' + handCount + (nullCount ? ' · entries declared without a meaningful example: ' + nullCount : ''));

// ---- per game: what its Trinity binaries expose, how the examples look and hold up there (details where the binaries are read below)
// Frontier tracks carbonengine/trinity; EVE pins its own engine fork (carbon.json carbon_trinity).
const resIndex = require('./res-index');
const GCONF = (() => { try { return JSON.parse(fs.readFileSync(path.join(EXDIR, '_games.json'), 'utf8')); } catch (e) { return { games: {}, ignoreRes: [] }; } })();
const enumNames = new Set(enums.map(e => e.name)), excNames = new Set(exceptions.map(e => e.name));
const apiMethodNames = new Set(); const apiAttrNames = new Set(); Object.values(classes).forEach(c => { c.methods.forEach(m => apiMethodNames.add(m.name)); c.attributes.concat(c.properties).forEach(a => apiAttrNames.add(a.name)); });
const valueEnum = {}; enums.forEach(e => { if (enumValuesOnly.has(e.name)) (e.values || []).forEach(v => { valueEnum[v] = e; }); });
// Evaluate an exposure condition with a game's known build flags (examples/_games.json): true / false, or null when a flag in
// it is not known for that game. Handles identifiers, numbers, !, ==, !=, &&, || and parentheses — what the shims use.
function evalCond(cond, flags){ const toks = String(cond).match(/[A-Za-z_]\w*|\d+|==|!=|&&|\|\||[!()]/g) || []; let i = 0;
  const prim = () => { const t = toks[i++]; if (t === '!'){ const v = prim(); return v === null ? null : !v; } if (t === '('){ const v = or(); i++; return v; }
    const val = x => /^\d+$/.test(x) ? +x : (Object.prototype.hasOwnProperty.call(flags, x) ? +flags[x] : null);
    let v = val(t); if (toks[i] === '==' || toks[i] === '!='){ const op = toks[i++]; const w = val(toks[i++]); if (v === null || w === null) return null; return op === '==' ? v === w : v !== w; }
    return v === null ? null : !!v; };
  const and = () => { let v = prim(); while (toks[i] === '&&'){ i++; const w = prim(); v = (v === false || w === false) ? false : (v === null || w === null) ? null : true; } return v; };
  const or = () => { let v = and(); while (toks[i] === '||'){ i++; const w = and(); v = (v === true || w === true) ? true : (v === null || w === null) ? null : false; } return v; };
  try { return or(); } catch (e) { return null; } }
const offIn = (o, id) => (o.offIn = o.offIn || []).push(id);
const games = [];
for (const g of GAMES){ const info = { id: g.id, label: g.label, workspace: g.workspace, engine: g.engine, stub: g.stub ? path.relative(g.workspace, g.stub).replace(/\\/g, '/') : null };
  const u = usageByGame[g.id]; info.usageMeta = u ? { root: u.root, dirs: u.dirs, generated: u.generated, files: u.files, trinityFiles: u.trinityFiles } : null;
  info.note = ((GCONF.games || {})[g.id] || {}).note || null;
  // what the package around the module defines in this workspace (helpers and Python-side singletons)
  const pk = path.join(g.workspace, 'packages/trinity'); const pkSrc = fs.existsSync(pk) ? fs.readdirSync(pk).filter(f => f.endsWith('.py')).map(f => fs.readFileSync(path.join(pk, f), 'utf8')).join('\n') : '';
  // Which Trinity this workspace ships: every _trinity_* module binary in eve/client/bin/x64. Exposed names are C string literals in
  // the binary (EXPOSURE_BEGIN / MAP_* / BLUE_REGISTER_ENUM register them by name), so a name in none of the binaries is exposed by
  // none of them. The module stub is not used for this: both workspaces' stubs lag their binaries (Frontier's lacks methods its
  // internal binary has; EVE's lists classes no EVE binary has). The binaries are trusted only when they contain every Trinity class
  // the game's own Python code uses; otherwise the game runs a Trinity fetched from elsewhere (EVE's updateBinaries.py installs the
  // build carbon.json pins) and nothing on disk says what it exposes, so the page marks nothing for that game.
  const binDir = path.join(g.workspace, 'eve/client/bin/x64');
  const bins = fs.existsSync(binDir) ? fs.readdirSync(binDir).filter(f => /^_trinity_\w+\.(pyd|dll)$/i.test(f)) : [];
  const B = new Set(); bins.forEach(f => { const buf = fs.readFileSync(path.join(binDir, f)); let st = -1;
    for (let i = 0; i < buf.length; i++){ const c = buf[i]; if ((c >= 48 && c <= 57) || (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || c === 95){ if (st < 0) st = i; continue; }
      if (st >= 0 && c === 0 && i - st >= 1 && i - st <= 96) B.add(buf.toString('latin1', st, i)); st = -1; } });
  const usedClasses = Object.keys((usageByGame[g.id] || {}).classes || {}).filter(n => classes[n]);
  const stale = bins.length ? usedClasses.filter(n => !B.has(n)) : [];
  const trusted = bins.length > 0 && stale.length === 0;
  // the binaries are only compared for the console summary below: they lag or are Windows-only, the page uses the source conditions
  const binInfo = bins.map(f => { const s = fs.statSync(path.join(binDir, f)); return { file: f, date: s.mtime.toISOString().slice(0, 10), mb: Math.round(s.size / 1048576) }; });
  info.flags = ((GCONF.games || {})[g.id] || {}).flags || {};   // the build flags this game's Trinity is built with (examples/_games.json)
  const offFor = x => x && x.cond && evalCond(x.cond, info.flags) === false;
  Object.values(classes).forEach(c => { if (offFor(c)) offIn(c, g.id); c.attributes.concat(c.properties, c.methods).forEach(x => { if (offFor(x)) offIn(x, g.id); }); });
  functions.forEach(f => { if (offFor(f)) offIn(f, g.id); }); enums.forEach(e => { if (offFor(e)) offIn(e, g.id); });
  const isOff = x => !!(x && x.offIn && x.offIn.includes(g.id));
  const methodOff = {}; Object.values(classes).forEach(c => c.methods.forEach(mm => { const off = isOff(c) || isOff(mm); methodOff[mm.name] = methodOff[mm.name] === undefined ? off : (methodOff[mm.name] && off); }));
  helpers.forEach(h => { const def = h.kind === 'function' ? new RegExp('^def ' + h.name + '\\(', 'm') : new RegExp('^' + h.name + '\\s*=', 'm'); if (!/^trinity module/.test(h.file || '') && !def.test(pkSrc)) mark(h, g.id); });   /* module singletons (settings, fontMan …) are registered by the engine itself; the rest must be in this game's packages/trinity */
  // the examples, adapted to this game and checked against it
  const R = (((GCONF.games || {})[g.id] || {}).replace) || []; const ignore = new Set((GCONF.ignoreRes || []).map(s => s.toLowerCase()));
  const RX = resIndex.build(g.workspace); const sofDir = 'res:/dx9/model/spaceobjectfactory/';
  const sof = { hulls: RX.names(sofDir + 'hulls', '.red'), factions: RX.names(sofDir + 'factions', '.red'), races: RX.names(sofDir + 'races', '.red') };
  const apply = code => R.reduce((s, [a, b]) => s.split(a).join(b), code);
  const issuesOf = code => { const out = new Set(); let m; const L_ = g.label;
    const reT = /\btrinity\.([A-Za-z_]\w*)/g; while ((m = reT.exec(code))){ const n = m[1];
      const off = x => 'trinity.' + n + ' is exposed only when ' + x.cond + ', and ' + L_ + "'s Trinity is built without it";
      if (classes[n] && isOff(classes[n])) out.add(off(classes[n]));
      else if (enumNames.has(n) && enumValuesOnly.has(n)) out.add('trinity.' + n + ' does not exist: its values are module constants (trinity.<VALUE>)');
      else if (enumNames.has(n) && enums.some(e => e.name === n && isOff(e))) out.add(off(enums.find(e => e.name === n)));
      else if (functions.some(f => f.name === n && isOff(f))) out.add(off(functions.find(f => f.name === n)));
      else if (helpers.some(h => h.name === n && (h.missingIn || []).includes(g.id))) out.add('trinity.' + n + ' is not defined by ' + L_ + "'s trinity package"); }
    const reM = /\.([A-Za-z_]\w*)\s*\(/g; while ((m = reM.exec(code))){ const n = m[1]; if (methodOff[n] && !jobMethods.has(n)){ const owner = Object.values(classes).find(c => c.methods.some(mm => mm.name === n)); const mm = owner.methods.find(x => x.name === n); out.add('.' + n + '() is exposed only when ' + (mm.cond || owner.cond) + ', and ' + L_ + "'s Trinity is built without it"); } }
    const reR = /res:\/[^'"\s)]+/g; while ((m = reR.exec(code))){ const p = m[0]; if (ignore.has(p.toLowerCase()) || p.endsWith('/')) continue; if (!RX.has(p)) out.add(p + ' is not shipped with ' + L_); }
    const chk = (h, f, r) => { h.split(';').forEach(x => { if (!sof.hulls.has(x.toLowerCase())) out.add('the hull ' + x + ' is not in ' + L_ + "'s SOF data"); }); if (!sof.factions.has(f.toLowerCase())) out.add('the faction ' + f + ' is not in ' + L_ + "'s SOF data"); if (!sof.races.has(r.toLowerCase())) out.add('the race ' + r + ' is not in ' + L_ + "'s SOF data"); };
    const reD = /'([a-z0-9_;]+):([a-z0-9_]+):([a-z0-9_]+)(?::[^']*)?'/gi; while ((m = reD.exec(code))) chk(m[1], m[2], m[3]);
    const reB = /\.Build\(\s*'([^']+)'\s*,\s*'([^']+)'\s*,\s*'([^']+)'\s*\)/g; while ((m = reB.exec(code))) chk(m[1], m[2], m[3]);
    return [...out]; };
  let adapted = 0, withIssues = 0;
  const visit = o => { (o.examples || []).forEach(x => { const code = apply(x.code); const iss = issuesOf(code); if (code === x.code && !iss.length) return; x.games = x.games || {}; x.games[g.id] = {}; if (code !== x.code){ x.games[g.id].code = code; adapted++; } if (iss.length){ x.games[g.id].issues = iss; withIssues++; } }); };
  Object.values(classes).forEach(c => { visit(c); c.methods.forEach(visit); c.attributes.concat(c.properties).forEach(visit); }); functions.forEach(visit); helpers.forEach(visit);
  info.examples = { adapted, withIssues };
  info.off = { classes: Object.values(classes).filter(isOff).length, members: Object.values(classes).reduce((n, c) => n + c.attributes.concat(c.properties, c.methods).filter(isOff).length, 0), functions: functions.filter(isOff).length, enums: enums.filter(isOff).length };
  games.push(info);
  console.log(g.label + ': engine ' + (g.engine || '?') + ' · flags ' + JSON.stringify(info.flags) + ' · switched off by them: ' + info.off.classes + ' classes, ' + info.off.members + ' members, ' + info.off.functions + ' functions, ' + info.off.enums + ' enums · ' + bins.length + ' Trinity binaries in the workspace' + (bins.length ? (trusted ? ', consistent with its Python' : ', OLDER than its Python (' + stale.length + ' used classes in none of them, e.g. ' + stale.slice(0, 3).join(', ') + ')') : '') + ' · examples adapted ' + adapted + ', with notes ' + withIssues + (info.usageMeta ? ' · usages from ' + info.usageMeta.trinityFiles + ' python files' : ' · no usages'));
}
const check = (games.find(x => BASE && x.id === BASE.id) || {}).check || null;

// ---- output
const list = Object.values(classes).sort((x, y) => x.name < y.name ? -1 : 1);
list.forEach(c => { c.subLabel = (subById[c.sub] || {}).label || c.sub || '?'; });
const perSub = {}; list.forEach(c => { const k = c.sub || '(unclassified)'; perSub[k] = perSub[k] || { classes: 0, attributes: 0, properties: 0, methods: 0 }; perSub[k].classes++; perSub[k].attributes += c.attributes.length; perSub[k].properties += c.properties.length; perSub[k].methods += c.methods.length; });
const out = {
  repo: ref ? ref[1] : 'carbonengine/trinity', ref: ref ? ref[2] : '', generated: new Date().toISOString().slice(0, 10),
  layers: Object.keys(data.LAYERS).map(id => ({ id, label: data.LAYERS[id].label, color: data.LAYERS[id].color })),
  subsystems: subs, perSub, classes: list, functions: functions.sort((x, y) => x.name < y.name ? -1 : 1), enums: enums.sort((x, y) => x.name < y.name ? -1 : 1), exceptions, interfaces: [...interfaces].sort(), helpers, singletons, jobMethods: [...jobMethods].sort(),
  games, baseGame: BASE ? BASE.id : null,
  totals: { classes: list.length, blocks, attributes: list.reduce((s, c) => s + c.attributes.length, 0), properties: list.reduce((s, c) => s + c.properties.length, 0), methods: list.reduce((s, c) => s + c.methods.length, 0), functions: functions.length, enums: enums.length, exceptions: exceptions.length, helpers: helpers.length,
    typed: list.reduce((s, c) => s + c.attributes.filter(a => a.type).length, 0), sigs: list.reduce((s, c) => s + c.methods.filter(m => m.sig && !m.sig.unknown).length, 0),
    handExamples: handCount, noExample: nullCount, methodsWithExample: list.reduce((s, c) => s + c.methods.filter(m => m.exampleKind === 'hand').length, 0) },
};
if (argv.includes('--json')) fs.writeFileSync(OUT_JSON, JSON.stringify(out, null, 1));
const T = out.totals;
console.log(`exposed classes ${T.classes} (${T.blocks} blocks) · attributes ${T.attributes} (${T.typed} typed) · properties ${T.properties} · methods ${T.methods} (${T.sigs} with a signature) · module functions ${T.functions} · enums ${T.enums} · exceptions ${T.exceptions} · package helpers ${T.helpers}${usage ? ' · usages from ' + usage.trinityFiles + ' python files' : ' · no usages for the base game (run scan-usages.js)'}`);
const unclassified = list.filter(c => !c.sub); if (unclassified.length) console.log('unclassified classes: ' + unclassified.map(c => c.name + ' (' + c.file + ')').join(', '));
if (WRITE){ let html = fs.readFileSync(HTML, 'utf8'); const m = /const API = [\s\S]*?;\n\/\* end API \*\//.exec(html); if (!m) throw new Error('API block not found in ' + HTML);
  html = html.replace(m[0], 'const API = ' + JSON.stringify(out) + ';\n/* end API */'); fs.writeFileSync(HTML, html); console.log('wrote API into ' + path.relative(ROOT, HTML)); }
