// Minimal parser for the YAML subset Trinity's text .red files use (4-space indented maps, `-   ` list items,
// `key: value` scalars, quoted strings, flow lists `[a, b, …]` that may continue on following lines).
// Enough for the SOF data files (hulls / factions / races / layouts / generic.red); not a general YAML parser.
'use strict';
function parseScalar(s){ s = s.trim(); if (s === '') return null; if (/^".*"$/.test(s)) return s.slice(1, -1); if (/^-?\d+(\.\d+)?(e-?\d+)?$/i.test(s)) return Number(s);
  if (s[0] === '['){ try { return JSON.parse(s.replace(/'/g, '"')); } catch (e) { return s; } } return s; }
function parseRed(text){
  const raw = text.split(/\r?\n/); const lines = [];
  // a value may continue on the next lines: a flow list (nested lists too) until its brackets balance, or a quoted
  // string until its closing quote (the writer wraps long paths; the parts are joined without a space)
  const open = l => { let depth = 0, inStr = false; for (let k = 0; k < l.length; k++){ const c = l[k]; if (c === '"' && l[k - 1] !== '\\') inStr = !inStr; else if (!inStr && c === '[') depth++; else if (!inStr && c === ']') depth--; } return { depth, inStr }; };
  for (let i = 0; i < raw.length; i++){ let l = raw[i]; if (!l.trim() || /^\s*#/.test(l)) continue;
    let st = open(l); while ((st.depth > 0 || st.inStr) && i + 1 < raw.length){ l += (st.inStr ? '' : ' ') + raw[++i].trim(); st = open(l); }
    lines.push(l); }
  let pos = 0; const anchors = {};   // `- &ID79` names an item, `*ID79` reuses it (a few EVE hulls share plane-set items this way)
  const indentOf = l => l.match(/^ */)[0].length;
  function parseBlock(){ const first = lines[pos]; if (!first) return null; return /^\s*-\s/.test(first) ? parseList(indentOf(first)) : parseMap(indentOf(first)); }
  function parseMap(indent){ const o = {};
    while (pos < lines.length){ const l = lines[pos]; const ind = indentOf(l); if (ind < indent) break; if (ind > indent) throw new Error('unexpected indent at line: ' + l);
      if (/^\s*-\s/.test(l)) break;
      const m = /^\s*("?[A-Za-z_][\w ]*"?)\s*:\s*(.*)$/.exec(l); if (!m) throw new Error('bad map line: ' + l);
      const key = m[1].replace(/^"|"$/g, ''); const rest = m[2]; pos++;
      if (rest.trim() === ''){ const next = lines[pos]; if (next && indentOf(next) > indent) o[key] = parseBlock(); else if (next && /^\s*-\s/.test(next) && indentOf(next) === indent) o[key] = parseList(indent); else o[key] = null; }
      else o[key] = parseScalar(rest); }
    return o; }
  function parseList(indent){ const a = [];
    while (pos < lines.length){ const l = lines[pos]; const ind = indentOf(l); if (ind !== indent || !/^\s*-\s/.test(l)) break;
      const body = l.replace(/^\s*-\s+/, ''); const itemIndent = l.length - body.length;   // column where the item's own lines start
      const anchor = /^&(\S+)\s*$/.exec(body);
      if (anchor){ pos++; const next = lines[pos]; const item = next && indentOf(next) > ind ? parseBlock() : null; anchors[anchor[1]] = item; a.push(item); }   // `- &name` with the item on the following lines
      else if (/^\*\S+$/.test(body.trim())){ a.push(anchors[body.trim().slice(1)] || null); pos++; }   // `- *name`
      else if (/^[A-Za-z_"][\w" ]*\s*:/.test(body)){ lines[pos] = ' '.repeat(itemIndent) + body; a.push(parseMap(itemIndent)); }   // map item: its first line becomes an ordinary map line
      else { a.push(parseScalar(body)); pos++; } }
    return a; }
  return parseBlock();
}
module.exports = { parseRed };
