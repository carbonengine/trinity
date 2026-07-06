// Regenerate the MORE enumeration from source, as a RAW CANDIDATE for review — NOT a drop-in replacement.
//
//   node docs/architecture/tools/regen-more.js [SubsystemId]
//
// It scans every tracked type definition, classifies it to a subsystem (subsystem-map.js), and emits
// `_regen-more.txt`: for each subsystem, the full list of source-derived rows  ["Name","kind","bases"].
//
// IMPORTANT — the live MORE block is an EDITORIAL artifact, so treat the output as a starting point, not a paste:
//   * MORE is a curated SUBSET (the raw candidate lists every type, including minor helpers you may not want shown).
//   * MORE base lists are SIMPLIFIED (framework mixins in HIDE_BASES are dropped); the raw candidate lists ALL bases.
// Use it to bootstrap a brand-new subsystem or to bulk-review, then reconcile against the curated MORE by hand.
// For routine drift detection after code changes, use audit.js instead.
'use strict';
const fs = require('fs'), path = require('path');
const lib = require('./explorer-lib');
const map = require('./subsystem-map');

const only = process.argv[2] || null;
const { MORE } = lib.getData();
const classify = lib.makeClassifier(map);
const decls = lib.scanDecls(map.defMacros);

// derivable types per subsystem (dedupe by name; prefer the own-file definition for kind/bases)
const bySub = {};
decls.forEach(d => { const sub = classify(d.name, d.file); if (!sub) return;
  (bySub[sub] = bySub[sub] || {});
  const own = path.basename(d.file).replace(/\.[^.]+$/, '') === d.name;
  if (!bySub[sub][d.name] || own) bySub[sub][d.name] = d; });

const q = s => '"' + String(s).replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"';
const subs = (only ? [only] : Object.keys(bySub).sort());
let out = '// RAW candidate MORE rows derived from source — see the header of regen-more.js. NOT a drop-in replacement:\n'
        + '// includes uncurated helper types and FULL (unsimplified) base lists. Reconcile against the curated MORE.\n\n';
const summary = [];
subs.forEach(sub => {
  const derived = bySub[sub] || {};
  const names = Object.keys(derived).sort();
  const curNames = new Set((MORE[sub] || []).map(r => r[0]));
  const added = names.filter(n => !curNames.has(n));
  const missing = [...curNames].filter(n => !derived[n]);   // in curated MORE but not derivable (external/renamed)
  out += '"' + sub + '": [\n' + names.map(n => { const d = derived[n];
    return '  [' + q(n) + ',' + q(d.kind) + ',' + q(d.bases) + ']' + (curNames.has(n) ? '' : '   // NEW'); }).join(',\n') + '\n],\n\n';
  summary.push({ sub, curatedMORE: curNames.size, sourceDerivable: names.length, newVsCurated: added.length, inMoreNotInSource: missing.length });
});
fs.writeFileSync(path.join(__dirname, '_regen-more.txt'), out);

console.log('Regenerated RAW candidate MORE → docs/architecture/tools/_regen-more.txt' + (only ? '  (subsystem: ' + only + ')' : '') + '\n');
console.log('per-subsystem  (curatedMORE → sourceDerivable, +new, -inMoreNotInSource):');
summary.forEach(s => console.log(`  ${s.sub}: ${s.curatedMORE} → ${s.sourceDerivable}  (+${s.newVsCurated} new, -${s.inMoreNotInSource} not-in-source)`));
console.log('\nReminder: this is a review aid — MORE is a curated subset with simplified bases. Do not paste wholesale.');
