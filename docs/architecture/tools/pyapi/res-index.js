// Answers "does res:/… exist in this workspace" the way the client mounts it: res:/ is the union of the res roots below, file
// names are case-insensitive, and an .fx effect resolves to its compiled permutations
// (graphics/effect.dx11|dx12|metal/…/<name>.sm_hi / .sm_lo / .sm_depth …) when the .fx source itself is not shipped.
'use strict';
const fs = require('fs'), path = require('path');
const ROOTS = ['carbon/client/res', 'carbon/common/res', 'eve/client/res', 'eve/common/res'];
function build(workspace){
  const files = new Set();
  for (const r of ROOTS){ const base = path.join(workspace, r); if (!fs.existsSync(base)) continue;
    (function walk(d, rel){ let es; try { es = fs.readdirSync(d, { withFileTypes: true }); } catch (e) { return; }
      for (const e of es){ const r2 = rel + e.name.toLowerCase(); if (e.isDirectory()) walk(path.join(d, e.name), r2 + '/'); else files.add(r2); } })(base, ''); }
  const compiled = new Set(); for (const f of files){ const m = /^graphics\/effect\.[a-z0-9]+\/(.*)\.sm_[a-z0-9]+$/.exec(f); if (m) compiled.add('graphics/effect/' + m[1] + '.fx'); }
  return { has(resPath){ const rel = String(resPath).replace(/^res:\//i, '').toLowerCase(); return files.has(rel) || compiled.has(rel); }, size: files.size,
    // base names (lower case, no extension) of the files below a res folder, any depth: SOF hulls / factions / races
    names(dir, ext){ const pre = String(dir).replace(/^res:\//i, '').toLowerCase().replace(/\/?$/, '/'); const out = new Set(); for (const f of files) if (f.startsWith(pre) && (!ext || f.endsWith(ext))) out.add(path.basename(f).replace(/\.[^.]+$/, '')); return out; } };
}
module.exports = { build, ROOTS };
