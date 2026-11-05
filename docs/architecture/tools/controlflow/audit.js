// Drift audit for the Trinity CONTROL-FLOW explorer (../../trinity-controlflow-explorer.html).
// See UPDATING.md. Pure Node, no deps, read-only. Run from anywhere: `node docs/architecture/tools/controlflow/audit.js`.
//
// The explorer's behaviour (renderers, code viewer, cv* resolver) is source-agnostic. Its DATA is the hand-curated
// `FLOWS[]` array: each codeable node is anchored to real source by an `fn` symbol or an `at` code-substring, and each
// flow lists the `sources` files the code viewer fetches. When the engine changes, anchors break and refs dangle.
// This tool re-runs the explorer's OWN resolver (extracted from the HTML, so it can't drift from the live behaviour)
// against your local working tree and reports what no longer resolves.
'use strict';
const fs = require('fs'), path = require('path'), { execSync } = require('child_process');

const ROOT = path.resolve(__dirname, '../../../..');                                   // docs/architecture/tools/controlflow -> repo root
const HTML = process.env.CF_EXPLORER_HTML || path.join(ROOT, 'docs/architecture/trinity-controlflow-explorer.html');
const html = fs.readFileSync(HTML, 'utf8');
const script = (html.match(/<script>([\s\S]*?)<\/script>/) || [])[1];
if (!script) { console.error('No <script> block found in ' + HTML); process.exit(2); }

// --- brace-match a top-level `function NAME(...) { ... }` out of the script (strings/comments aware) ---
function grab(name){
  const i = script.indexOf('function ' + name + '(');
  if (i < 0) throw new Error('resolver function not found in HTML (renamed?): ' + name);
  let k = script.indexOf('{', i), depth = 0, str = null, esc = false;
  for (; k < script.length; k++){ const c = script[k];
    if (str){ if (esc) esc = false; else if (c === '\\') esc = true; else if (c === str) str = null; continue; }
    if (c === '"' || c === "'" || c === '`'){ str = c; continue; }
    if (c === '/' && script[k+1] === '/'){ while (k < script.length && script[k] !== '\n') k++; continue; }
    if (c === '{') depth++; else if (c === '}'){ depth--; if (depth === 0){ k++; break; } } }
  return script.slice(i, k);
}
// the explorer's real symbol resolver — indirect-eval'd into the global scope (so it's callable below even under
// 'use strict') so the audit matches the live code viewer exactly
(0, eval)(['cvStrip','cvIsDef','cvDefSpan','cvScan','cvParseSym','cvSymbols','cvCamel','cvFindLine','cvPickBest'].map(grab).join('\n'));

// --- extract a top-level `[...]` / `{...}` literal by name ---
function extractLiteral(name){
  const m = new RegExp('const\\s+' + name + '\\s*=').exec(script);
  if (!m) throw new Error('literal not found in HTML: ' + name);
  let k = m.index + m[0].length; while (k < script.length && script[k] !== '[' && script[k] !== '{') k++;
  const open = script[k], close = open === '[' ? ']' : '}'; let depth = 0, str = null, esc = false, start = k;
  for (; k < script.length; k++){ const c = script[k];
    if (str){ if (esc) esc = false; else if (c === '\\') esc = true; else if (c === str) str = null; continue; }
    if (c === '"' || c === "'" || c === '`'){ str = c; continue; }
    if (c === '/' && script[k+1] === '/'){ while (k < script.length && script[k] !== '\n') k++; continue; }
    if (c === open) depth++; else if (c === close){ depth--; if (depth === 0){ k++; break; } } }
  return script.slice(start, k);
}
const FLOWS = eval('(' + extractLiteral('FLOWS') + ')');
const GROUPS = eval('(' + extractLiteral('GROUPS') + ')');   // topic groups per phase (overview structure)
const FRAME = eval('(' + extractLiteral('FRAME') + ')');     // frame timeline (lanes / stages / links)
const byId = {}; FLOWS.forEach(f => byId[f.id] = f);
const REF = (script.match(/REF\s*=\s*['"]([^'"]+)['"]/) || [])[1] || '(unknown)';

// git-tracked files (exactly what the code viewer can fetch from GitHub at REF)
const tracked = new Set(execSync('git ls-files', { cwd: ROOT, maxBuffer: 1 << 28 }).toString().split('\n').filter(Boolean));

const fileCache = {};
function load(p){ if (fileCache[p] !== undefined) return fileCache[p];
  let o; try { o = { path: p, txt: fs.readFileSync(path.join(ROOT, p), 'utf8') }; } catch (e) { o = { path: p, txt: '', MISSING: true }; }
  return fileCache[p] = o; }
function loadFiles(flow){ return (flow.sources || []).map(s => load(s.path)); }

// --- replicate showCode()'s resolution: does this node's anchor still mark real code? ---
function resolve(files, sym, atHint, proseLabel){
  const live = files.filter(f => !f.MISSING);
  if (atHint){                                                                          // exact code-substring, matched on cvStrip'd text
    for (const f of live){ const sl = cvStrip(f); for (let L = 0; L < sl.length; L++) if (sl[L].indexOf(atHint) >= 0)
      return { status: 'OK', via: 'at', at: atHint, file: f.path, line: L + 1 }; }
    return { status: 'NONE', via: 'at', at: atHint };
  }
  const syms = cvSymbols(sym); let toks = [], classHint = null, treeWould = false;
  if (syms.length > 1) toks = syms.map(s => cvParseSym(s).token).filter(Boolean);
  else if (syms.length === 1){ const p = cvParseSym(syms[0]); classHint = p.classHint;
    if (p.token){ toks = [p.token]; const best = cvPickBest(live, p.token, p.classHint);
      if (best.q < 2 && p.classHint && /^[A-Z]/.test(p.classHint)) treeWould = true; } }
  if (!toks.length && proseLabel){ const cand = cvCamel(proseLabel); if (cand){ const r = cvPickBest(live, cand, null); if (r.q >= 2) toks = [cand]; } }
  let defs = 0, calls = 0, refs = 0, first = null;
  for (const f of live) for (const t of toks){ if (!t) continue; for (const o of cvScan(f, t)){
    if (o.kind === 'def') defs++; else if (o.kind === 'call') calls++; else refs++;
    if (!first) first = { file: f.path, line: o.line + 1, kind: o.kind }; } }
  if (defs + calls + refs > 0) return { status: 'OK', via: 'fn', toks, defs, calls, refs, first };
  if (treeWould){                                                                       // no local hit but classHint is a Capitalised class → live explorer would tree-fetch its file
    const cls = classHint.toLowerCase();
    const ownFileIsSource = live.some(f => f.path.split('/').pop().replace(/\.[^.]+$/, '').toLowerCase() === cls);
    if (ownFileIsSource) return { status: 'NONE', via: 'fn', toks, note: 'class file is a flow source but the symbol is gone (renamed/removed)' };  // real drift, not a live-fetch case
    return { status: 'TREE?', via: 'fn', toks, classHint };                            // genuine cross-class ref; the live tree-fetch at REF resolves it
  }
  return { status: 'NONE', via: 'fn', toks };
}

// --- replicate showCode()'s line choice for a single `Class::name` symbol (no `at`): the marks only know the bare name,
// so the viewer prefers a definition line containing `Class::name`, else the class-qualified line cvPickBest found (q3),
// else the best-ranked mark. Returns the opened line when it is ANOTHER class's definition (i.e. the anchor opens the wrong function).
function wrongClassDef(files, sym){
  const syms = cvSymbols(sym); if (syms.length !== 1) return null;
  const p = cvParseSym(syms[0]); if (!p.token || !p.classHint) return null;
  const live = files.filter(f => !f.MISSING); const q = p.classHint + '::' + p.token;
  const marks = []; const seen = new Set();
  for (let fi = 0; fi < live.length && marks.length < 400; fi++) for (const o of cvScan(live[fi], p.token)){
    if (marks.length >= 400) break; const k = fi + ':' + o.line; if (seen.has(k)) continue; seen.add(k); marks.push({ fi, line: o.line, kind: o.kind, chk: o.chk }); }
  marks.sort((a, b) => a.fi - b.fi || a.line - b.line);
  const text = m => (live[m.fi].txt.split('\n')[m.line] || '');
  if (marks.some(m => m.kind === 'def' && text(m).indexOf(q) >= 0)) return null;           // its own definition wins
  if (cvPickBest(live, p.token, p.classHint).q === 3) return null;                          // a Class::name line exists (call / declaration)
  const rank = m => m.kind === 'def' ? 0 : m.chk ? 1 : m.kind === 'call' ? 2 : 3; let bm = null;
  for (const m of marks) if (!bm || rank(m) < rank(bm)) bm = m;
  if (!bm || bm.kind !== 'def') return null;                                                // a call / use of the name: not another class's body
  return { file: live[bm.fi].path, line: bm.line + 1, text: text(bm).trim().slice(0, 90) };
}

// resolver + data for other tools (tools/deps/scan-deps.js uses resolve() to place every flow step in a subsystem);
// the report below runs only when this file is executed directly
module.exports = { ROOT, HTML, REF, FLOWS, byId, GROUPS, tracked, resolve, wrongClassDef, loadFiles, extractLiteral };
if (require.main === module) runAudit();
function runAudit(){
// classify every codeable node/message across every flow
const broken = [], tree = [], structural = [], badRef = [], missingSrc = [], wrongFn = [];
let okCount = 0, nodeCount = 0, downstream = 0;
// frame timeline: every stage sits in a declared lane, names existing flows, and every link joins two stages
{ const laneIds = new Set((FRAME.lanes || []).map(l => l.id)), stageIds = new Set((FRAME.stages || []).map(s => s.id));
  (FRAME.stages || []).forEach(s => { if (!laneIds.has(s.lane)) badRef.push('frame/' + s.id + '  lane→' + s.lane + '  (no such lane)');
    [s.flow].concat(s.flows || []).forEach(fl => { if (fl && !byId[fl]) badRef.push('frame/' + s.id + '  flow→' + fl + '  (no such flow)'); }); });
  (FRAME.links || []).forEach(k => { if (!stageIds.has(k.from) || !stageIds.has(k.to)) badRef.push('frame link ' + k.from + '→' + k.to + '  (endpoint not a stage id)'); }); }
for (const f of FLOWS){
  const files = loadFiles(f);
  const hasLive = files.some(f => !f.MISSING);                                          // if a flow's sources are ALL missing, its anchor failures are downstream of that (reported under MISSING), not separate "broken anchors"
  (f.sources || []).forEach(s => { if (!tracked.has(s.path)) missingSrc.push(f.id + '  →  ' + s.path + (fs.existsSync(path.join(ROOT, s.path)) ? '  (on disk but NOT git-tracked → 404s in the viewer)' : '  (does not exist)')); });
  const nodeIds = new Set();
  if (f.kind === 'activity'){
    (f.nodes || []).forEach(n => { nodeIds.add(n.id); if (n.kind === 'start' || n.kind === 'end') return; nodeCount++;
      const r = resolve(files, n.fn, n.at, n.label); const anchored = !!(n.fn || n.at);
      if (r.status === 'OK'){ okCount++; const w = !n.at && n.fn ? wrongClassDef(files, n.fn) : null; if (w) wrongFn.push({ f: f.id, id: n.id, anchor: 'fn:' + n.fn, w }); }
      else if (r.status === 'TREE?') tree.push({ f: f.id, id: n.id, label: n.label, r });
      else if (anchored) (hasLive ? broken.push({ f: f.id, id: n.id, label: n.label, anchor: n.at ? ('at:' + n.at) : ('fn:' + n.fn), r }) : downstream++);
      else structural.push(f.id + '/' + n.id + '  ' + JSON.stringify(n.label).slice(0, 60)); });
    (f.edges || []).forEach(e => { if (!nodeIds.has(e.from) || !nodeIds.has(e.to)) badRef.push(f.id + '  edge ' + e.from + '→' + e.to + '  (endpoint not a node id)'); });
  } else if (f.kind === 'sequence'){
    const parts = f.participants || [];
    (f.steps || []).forEach(s => { if (!s.label) return; nodeCount++;
      const pl = (parts.find(p => p.id === s.to) || {}).label || '';
      const symFor = (/^[A-Z][A-Za-z0-9_]*$/.test(pl) ? pl + '::' : '') + (s.label || '');
      const r = resolve(files, symFor, s.at, undefined); const anchored = !!s.at;      // messages resolve from participant::label unless an explicit `at`
      if (r.status === 'OK'){ okCount++; const w = !s.at ? wrongClassDef(files, symFor) : null; if (w) wrongFn.push({ f: f.id, id: 'n' + s.n, anchor: symFor, w }); }
      else if (r.status === 'TREE?') tree.push({ f: f.id, id: 'n' + s.n, label: s.label, r });
      else if (anchored) (hasLive ? broken.push({ f: f.id, id: 'n' + s.n, label: s.label, anchor: 'at:' + s.at, r }) : downstream++);
      else structural.push(f.id + '/n' + s.n + '  ' + JSON.stringify(s.label).slice(0, 60) + '  (msg resolves from participant::label)'); });
  }
  // cross-refs: related + node/step sub → must point at a real flow id
  (f.related || []).forEach(r => { if (!byId[r]) badRef.push(f.id + '  related→' + r + '  (no such flow)'); });
  (f.nodes || []).forEach(n => { if (n.sub && !byId[n.sub]) badRef.push(f.id + '/' + n.id + '  sub→' + n.sub + '  (no such flow)'); });
  (f.steps || []).forEach(s => { if (s.sub && !byId[s.sub]) badRef.push(f.id + '/n' + s.n + '  sub→' + s.sub + '  (no such flow)'); });
  if (!f.parent && !f.group) badRef.push(f.id + '  no group  (every top-level flow names a topic group of its phase; see GROUPS in the html)');
  if (f.group && GROUPS[f.phase] && !GROUPS[f.phase].includes(f.group)) badRef.push(f.id + '  group "' + f.group + '"  (not listed under phase ' + f.phase + ' in GROUPS)');
  if (f.parent && f.group) badRef.push(f.id + '  has both parent and group  (a lane flow nests under its overview; drop group)');
  if (f.parent){ const P = byId[f.parent]; const drillsIn = P && [...(P.nodes || []), ...(P.steps || []), ...(P.participants || [])].some(x => x.sub === f.id);
    if (!P) badRef.push(f.id + '  parent→' + f.parent + '  (no such flow)'); else if (!drillsIn) badRef.push(f.id + '  parent→' + f.parent + '  (parent never drills into this flow)'); }
}

// --- report ---
const P = (...a) => console.log(...a);
P('Trinity control-flow explorer audit');
P('  html : ' + path.relative(ROOT, HTML));
P('  REF  : ' + REF + '   (⚠ the code viewer fetches source live at this tag — audit a working tree that matches it, and push the tag)');
P('  flows: ' + FLOWS.length + '   codeable nodes/messages: ' + nodeCount + '   (OK ' + okCount + ' · needs-live ' + tree.length + ' · broken ' + broken.length + ' · unanchored ' + structural.length + (downstream ? ' · ' + downstream + ' downstream-of-missing-source' : '') + ')');

P('\n=== BROKEN ANCHORS (act on these) — a declared fn/at no longer resolves in the flow\'s sources ===');
if (!broken.length) P('  none 🎉');
broken.forEach(b => { P('  ✗ ' + (b.f + '/' + b.id).padEnd(24) + ' ' + b.anchor); P('      label: ' + JSON.stringify(b.label) + (b.r && b.r.note ? '   — ' + b.r.note : '')); });

P('\n=== WRONG-CLASS ANCHORS (act on these) — a `Class::name` anchor opens ANOTHER class\'s definition of `name` ===');
if (!wrongFn.length) P('  none');
wrongFn.forEach(x => { P('  ✗ ' + (x.f + '/' + x.id).padEnd(24) + ' ' + x.anchor); P('      opens ' + x.w.file.split('/').pop() + ':' + x.w.line + '  ' + x.w.text + '   → anchor with `at` on the intended definition line'); });

P('\n=== DANGLING CROSS-REFS (act on these) — sub / related / edge points at something missing ===');
if (!badRef.length) P('  none');
badRef.forEach(x => P('  ✗ ' + x));

P('\n=== MISSING / UNTRACKED SOURCE FILES (act on these) — a flow lists a file the viewer cannot fetch ===');
if (!missingSrc.length) P('  none');
missingSrc.forEach(x => P('  ✗ ' + x));

P('\n=== NEEDS LIVE FETCH (informational) — no local hit; the classHint tree-fallback resolves it against GitHub ===');
if (!tree.length) P('  none');
tree.forEach(t => P('  ~ ' + (t.f + '/' + t.id).padEnd(24) + ' [' + t.r.toks.join(',') + ']  classHint ' + t.r.classHint + '   ' + JSON.stringify(t.label).slice(0, 50)));

P('\n=== UNANCHORED (informational) — nodes/messages with no fn/at that mark nothing (structural / prose, usually intentional) ===');
P('  ' + structural.length + ' node(s):');
structural.forEach(x => P('    · ' + x));

const problems = broken.length + badRef.length + missingSrc.length + wrongFn.length;
P('\n' + (problems ? ('!!! ' + problems + ' problem(s) to fix') : 'ALL GOOD — every declared anchor resolves, all cross-refs + source files valid'));
process.exitCode = problems ? 1 : 0;
}
