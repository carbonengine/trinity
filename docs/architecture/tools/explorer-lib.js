// Shared helpers for the Trinity architecture-explorer maintenance tools (audit.js, regen-more.js, build-declmap.js).
// See UPDATING.md for how these fit together. Pure Node, no dependencies; run from anywhere (paths are resolved
// relative to this file's location inside the repo).
'use strict';
const fs = require('fs'), path = require('path'), { execSync } = require('child_process');

const ROOT = path.resolve(__dirname, '../../..');                       // docs/architecture/tools -> repo root
const HTML = process.env.EXPLORER_HTML || path.join(ROOT, 'docs/architecture/trinity-architecture-explorer.html');

// --- pull a top-level `const NAME = [...]/{...}` literal out of the HTML, skipping strings & comments ---
function extractLiteral(src, name){
  const m = new RegExp('const\\s+' + name + '\\s*=').exec(src);
  if (!m) throw new Error('literal not found in HTML: ' + name);
  let k = m.index + m[0].length;
  while (k < src.length && src[k] !== '[' && src[k] !== '{') k++;
  const open = src[k], close = open === '[' ? ']' : '}';
  let depth = 0, str = null, esc = false, start = k;
  for (; k < src.length; k++){
    const c = src[k];
    if (str){ if (esc) esc = false; else if (c === '\\') esc = true; else if (c === str) str = null; continue; }
    if (c === '"' || c === "'" || c === '`'){ str = c; continue; }
    if (c === '/' && src[k+1] === '/'){ while (k < src.length && src[k] !== '\n') k++; continue; }
    if (c === '/' && src[k+1] === '*'){ k += 2; while (k < src.length && !(src[k] === '*' && src[k+1] === '/')) k++; k++; continue; }
    if (c === open) depth++;
    else if (c === close){ depth--; if (depth === 0){ k++; break; } }
  }
  return src.slice(start, k);
}

// parse the explorer's embedded data blocks
function getData(){
  const html = fs.readFileSync(HTML, 'utf8');
  const out = { html };
  ['SUBSYS','MORE','GROUPERS','DETAIL','DECL_FILE','LAYERS'].forEach(n => { out[n] = eval('(' + extractLiteral(html, n) + ')'); });
  return out;
}

// git-tracked C++ sources (exactly what the viewer fetches from GitHub), excluding test doubles
function trackedSources(){
  return execSync('git ls-files', { cwd: ROOT, maxBuffer: 1 << 28 }).toString().split('\n').filter(Boolean)
    .filter(p => /\.(h|hpp|hxx|inl|cpp|cxx|cc)$/i.test(p))
    .filter(p => !/(^|\/)tests?\//i.test(p));
}
function esc(s){ return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'); }

// scan every tracked source for TYPE DEFINITIONS -> [{name, kind, bases, file}]
//  - BLUE_CLASS/INTERFACE/… macros, struct/class/union definitions (name followed by ':'/'{'), enum definitions,
//  - and whitelisted generator macros that define a type as their first argument (e.g. SOCKET_PARAM_DECLARE).
// Forward declarations (`class X;`) are excluded (the struct/class/enum alternatives all require a '{' or base list).
function scanDecls(defMacros){
  const files = trackedSources();
  const macroAlt = (defMacros && defMacros.length)
    ? '|\\b(?:' + defMacros.map(esc).join('|') + ')\\(\\s*([A-Za-z_]\\w*)\\s*,' : '';
  //  g1=BLUE name  g2=BLUE bases (":…" up to { or ;)  g3=struct/class/union kw  g4=name  g5=bases  g6=enum name  g7=macro name
  const reSrc = '\\bBLUE_(?:CLASS|INTERFACE|ABSTRACT_CLASS|ABSTRACTCLASS|TEMPLATE_CLASS|SINGLETON|STRUCT)\\(\\s*([A-Za-z_]\\w*)\\s*\\)(\\s*:[^{;]*)?'
    + '|\\b(struct|class|union)\\s+(?:alignas\\s*\\([^)]*\\)\\s*)?([A-Za-z_]\\w*)\\b(?!\\s*::)(?:\\s+final)?\\s*(:[^{;]*)?\\{'   // (?!::) skips qualified specialisations, e.g. struct std::hash<X> {
    + '|\\benum(?:\\s+class)?\\s+([A-Za-z_]\\w*)\\b\\s*(?::[^{]*)?\\{'
    + macroAlt;
  const cleanBases = raw => !raw ? '' : raw.replace(/^\s*:/, '').split(',')
    .map(s => s.replace(/\b(public|private|protected|virtual)\b/g, '').replace(/<[^>]*>/g, '').trim()).filter(Boolean).join(',');
  const decls = [];
  files.forEach(rel => {
    // blank comments and string / raw-string literal contents (same length, newlines kept) so commented-out code and
    // code embedded in strings (e.g. the Metal prelude in shadercompiler/MSLInclude.h) are not taken as definitions
    const text = blankCommentsAndStrings(fs.readFileSync(path.join(ROOT, rel), 'utf8'));
    const re = new RegExp(reSrc, 'g');
    let m;
    while ((m = re.exec(text)) !== null){
      const name = m[1] || m[4] || m[6] || m[7];
      if (!name) continue;
      const lineStart = text.lastIndexOf('\n', m.index) + 1;
      const lineEnd = text.indexOf('\n', m.index); const line = text.slice(lineStart, lineEnd < 0 ? text.length : lineEnd);
      if (/#\s*define/.test(line)) continue;                              // skip the macro's own #define line
      // …and the continuation lines of a multi-line #define body (previous physical lines ending in '\')
      let ls = lineStart, inMacro = false;
      while (ls > 0){ const pe = ls - 1; const ps = text.lastIndexOf('\n', pe - 1) + 1; const prev = text.slice(ps, pe).replace(/\r$/, '');
        if (!/\\\s*$/.test(prev)) break; if (/#\s*define/.test(prev)){ inMacro = true; break; } ls = ps; }
      if (inMacro) continue;
      const kind = m[1] ? (/BLUE_(?:INTERFACE|ABSTRACT)/.test(m[0]) ? 'interface' : 'class')
                 : m[3] ? m[3]
                 : m[6] ? 'enum'
                 : 'class';                                              // generator-macro type
      decls.push({ name, kind, bases: cleanBases(m[2] || m[5]), file: rel });
    }
  });
  return decls;
}

// replace the contents of //, /* */ comments, "…" / '…' literals and C++ raw strings R"d(…)d" with spaces, keeping
// length and newlines so match offsets and line numbers stay valid
function blankCommentsAndStrings(src){
  const out = src.split('');
  const blank = (a, b) => { for (let k = a; k < b; k++) if (out[k] !== '\n') out[k] = ' '; };
  let i = 0;
  while (i < src.length){
    const c = src[i], d = src[i + 1];
    if (c === '/' && d === '/'){ const e = src.indexOf('\n', i); const end = e < 0 ? src.length : e; blank(i, end); i = end; continue; }
    if (c === '/' && d === '*'){ const e = src.indexOf('*/', i + 2); const end = e < 0 ? src.length : e + 2; blank(i, end); i = end; continue; }
    if (c === 'R' && d === '"' && !/[A-Za-z0-9_]/.test(src[i - 1] || '')){
      const open = src.indexOf('(', i + 2);
      if (open > 0 && open - i < 20){ const delim = ')' + src.slice(i + 2, open) + '"'; const e = src.indexOf(delim, open); const end = e < 0 ? src.length : e + delim.length; blank(i + 2, end - 1); i = end; continue; }
    }
    if (c === '"' || c === "'"){
      let j = i + 1; while (j < src.length && src[j] !== c && src[j] !== '\n'){ if (src[j] === '\\') j++; j++; }
      blank(i + 1, j); i = j + 1; continue;
    }
    i++;
  }
  return out.join('');
}

// names of every NAMED namespace defined in tracked source (`namespace X {`). Kept separate from scanDecls so the
// candidate / unclassified lists stay type-only; audit.js uses it only to accept curated rows of kind "namespace"
// (e.g. PostProcessBlur, Tr2RenderContextEnum) as defined.
function scanNamespaces(){
  const names = new Set();
  trackedSources().forEach(rel => {
    const text = fs.readFileSync(path.join(ROOT, rel), 'utf8');
    const re = /\bnamespace\s+([A-Za-z_]\w*)\s*\{/g;
    let m;
    while ((m = re.exec(text)) !== null) names.add(m[1]);
  });
  return names;
}

// file(+class) -> subsystem id, or null if it falls in a shared zone the map doesn't cover yet
function makeClassifier(map){
  return function classify(name, file){
    if (map.classOverrides[name]) return map.classOverrides[name];
    const base = path.basename(file).replace(/\.[^.]+$/, '');
    if (map.fileOverrides[base]) return map.fileOverrides[base];
    for (const r of map.dirRules){ if (file.startsWith(r.prefix)) return r.subsystem; }
    return null;
  };
}

module.exports = { ROOT, HTML, extractLiteral, getData, trackedSources, scanDecls, scanNamespaces, makeClassifier, esc };
