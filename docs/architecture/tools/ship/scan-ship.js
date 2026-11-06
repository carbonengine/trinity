#!/usr/bin/env node
// Reads the SOF data of example ships (and surveys every hull) for docs/architecture/trinity-ship-composition.html,
// once per game: Frontier and EVE ship different SOF data from different Perforce workspaces, and the page switches
// between them.
//
//   node docs/architecture/tools/ship/scan-ship.js [--frontier <workspace>] [--eve <workspace>] [--dna <game>=<dna> …] [--json] [--write]
//
//   --frontier  the synced Frontier workspace (default C:/Perforce/christophv-wfh_streams)
//   --eve       the synced EVE workspace (default C:/Perforce/christophvlad_remote/eve/branches/development/MAINLINE)
//               In both, the SOF data is eve/client/res/dx9/model/SpaceObjectFactory/: hulls/, factions/ (Frontier also
//               has factions/corporations/), races/, layouts/, materials/, generic.red — the text .red files; data.red
//               is the bundle EveSOFDataMgr actually loads (sofService.py), built from them. A workspace that is not
//               on disk is skipped and the page shows only the other game.
//   --dna       an example DNA string for one game, `frontier=<dna>` or `eve=<dna>` (`hull[;hull2]:faction:race[:cmd?arg[;arg]]*`,
//               see EveSOFDNA::Setup); repeatable. A game given --dna loses its defaults. Defaults: the examples below,
//               taken from each workspace's graphic ID export (eve/autobuild/staticData/Export/graphicIDs.yaml:
//               sofHullName / sofFactionName / sofRaceName / sofLayout; the client writes a layout as `layout?<name>`)
//   --json      also write ship-data.json next to this script (for inspection; the page embeds the same data)
//   --write     splice the data into the HTML as `const SHIPDATA = {...}`
//
// Nothing here calls p4; the workspaces are read as plain files. The hull sections are counted as the factory reads
// them (EveSOF::Setup* in trinity/Eve/SpaceObjectFactory/EveSOF.cpp), so the page can show "this ship has N of these".
'use strict';
const fs = require('fs'), path = require('path'), cp = require('child_process');
const { parseRed } = require('./redyaml');
const argv = process.argv.slice(2);
const opt = (n, d) => { const i = argv.indexOf(n); return i >= 0 ? argv[i + 1] : d; };
const ROOT = path.resolve(__dirname, '..', '..', '..', '..');
const HTML = path.join(ROOT, 'docs/architecture/trinity-ship-composition.html');
const OUT_JSON = path.join(__dirname, 'ship-data.json');
const SOF_REL = 'eve/client/res/dx9/model/SpaceObjectFactory';
const GAMES = [
  { id: 'frontier', label: 'Frontier', root: opt('--frontier', 'C:/Perforce/christophv-wfh_streams'), geometry: 'CMF (.cmf)',
    dnas: [ 'data_cr_heavy_01:dataist_generic:dataist',                          // cruiser (the Python API page's example ship)
            'data_frig_assa_01:dataist_ship_01:dataist',                         // assault frigate: decal area, sprite set, child set
            'sta_gen_01v01:station_generic_01:generic:layout?strl_sta_gen_01v01' ] },   // station: planes, haze, lights, child sets, a layout
  { id: 'eve', label: 'EVE', root: opt('--eve', 'C:/Perforce/christophvlad_remote/eve/branches/development/MAINLINE'), geometry: 'Granny (.gr2)',
    dnas: [ 'mf4_t1:minmatarbase:minmatar',                                      // Rifter: turrets, banners, decals, SOF5 children + SOF6 child sets
            'ab1_t1:amarrbase:amarr',                                            // Apocalypse: battleship, spotlights, 16 turret locators
            'mo1_t1:angelbase:angel:layout?library_generic' ] },                 // Angel pirate outpost: mobile, pre-SOF6, a layout
];
argv.forEach((a, i) => { if (a !== '--dna' || !argv[i + 1]) return; const m = /^(\w+)=(.+)$/.exec(argv[i + 1]); const g = m && GAMES.find(x => x.id === m[1]);
  if (!g){ console.error('--dna needs <game>=<dna> with game ' + GAMES.map(x => x.id).join(' / ') + ': ' + argv[i + 1]); process.exit(1); }
  if (!g.custom){ g.custom = true; g.dnas = []; } g.dnas.push(m[2]); });
const ref = (() => { try { return cp.execSync('git describe --tags --exact-match HEAD', { cwd: ROOT, stdio: ['ignore', 'pipe', 'ignore'] }).toString().trim(); } catch (e) { try { return cp.execSync('git rev-parse --short HEAD', { cwd: ROOT }).toString().trim(); } catch (e2) { return '?'; } } })();

const len = v => Array.isArray(v) ? v.length : 0;
const names = v => (Array.isArray(v) ? v : []).map(x => (x && (x.name || x.redFilePath || x.path || x.resPath)) || '?');
const BUILD_CLASSES = ['ship', 'mobile', 'stationary', 'swarm', 'extension'];   // EveSOFDNA.cpp s_dnaClasses, index = EveSOFDataHull::BuildClass
// every .red below a folder, by base name (Frontier keeps some factions in factions/corporations/)
function redIndex(dir){ const idx = {}; (function walk(d){ if (!fs.existsSync(d)) return; for (const e of fs.readdirSync(d, { withFileTypes: true })){ const p = path.join(d, e.name); if (e.isDirectory()) walk(p); else if (e.name.endsWith('.red')) idx[e.name.slice(0, -4).toLowerCase()] = p; } })(dir); return idx; }

function hullSummary(h){ if (!h) return null;
  const area = a => ({ name: a.name, shader: a.shader || null, textures: len(a.textures), parameters: len(a.parameters), index: a.index == null ? null : a.index, count: a.count == null ? null : a.count, areaType: a.areaType == null ? null : a.areaType });
  // banner sets keep their items under `banners`, every other set under `items`
  const set = s => ({ name: (s && s.name) || null, items: len(s && s.items) || len(s && s.banners), group: s && s.groupIndex != null ? s.groupIndex : null, visibilityGroup: (s && s.visibilityGroup) || null, skinned: s && s.skinned != null ? s.skinned : null });
  return { name: h.name, category: h.category || null, buildClass: BUILD_CLASSES[h.buildClass || 0], sof6: !!h.sof6, geometry: h.geometryResFilePath || null,
    boundingRadius: Array.isArray(h.boundingSphere) ? h.boundingSphere[3] : null, isSkinned: !!h.isSkinned, castShadow: h.castShadow == null ? null : !!h.castShadow, impactEffectType: h.impactEffectType == null ? null : h.impactEffectType,
    areas: { opaque: (h.opaqueAreas || []).map(area), decal: (h.decalAreas || []).map(area), transparent: (h.transparentAreas || []).map(area), additive: (h.additiveAreas || []).map(area), distortion: (h.distortionAreas || []).map(area) },
    spriteSets: (h.spriteSets || []).map(set), spotlightSets: (h.spotlightSets || []).map(set), planeSets: (h.planeSets || []).map(set), spriteLineSets: (h.spriteLineSets || []).map(set), hazeSets: (h.hazeSets || []).map(set),
    lightSets: (h.lightSets || []).map(set), decalSets: (h.decalSets || []).map(set), banners: len(h.banners), bannerSets: (h.bannerSets || []).map(set),
    booster: h.booster ? { items: len(h.booster.items), hasTrails: !!h.booster.hasTrails } : null,
    soundEmitters: names(h.soundEmitters), audioPosition: !!h.audioPosition, controllers: names(h.controllers),
    children: (h.children || []).map(c => ({ name: (c && c.name) || null, redFilePath: (c && c.redFilePath) || null, groupIndex: c && c.groupIndex != null ? c.groupIndex : null })),
    childSets: (h.childSets || []).map(s => ({ name: (s && s.name) || null, visibilityGroup: (s && s.visibilityGroup) || null, items: ((s && s.items) || []).map(i => (i && (i.redFilePath || i.name)) || '?') })),
    animations: len(h.animations), instancedMeshes: (h.instancedMeshes || []).map(m => ({ name: (m && m.name) || null, geometry: (m && m.geometryResPath) || null })),
    locatorTurrets: names(h.locatorTurrets), locatorSets: (h.locatorSets || []).map(s => ({ name: s && s.name, locators: len(s && s.locators) })),
    modelRotationCurvePath: h.modelRotationCurvePath || null, modelTranslationCurvePath: h.modelTranslationCurvePath || null, defaultPattern: h.defaultPattern || null }; }
function factionSummary(f){ if (!f) return null; const at = f.areaTypes || {};
  return { name: f.name, description: f.description || null, resPathInsert: f.resPathInsert || null, areaTypes: Object.keys(at).filter(k => k !== 'type').map(k => ({ area: k, materials: ['material1', 'material2', 'material3', 'material4'].filter(m => at[k] && at[k][m]).map(m => at[k][m]), colorType: at[k] && at[k].colorType })),
    colorSet: f.colorSet ? Object.keys(f.colorSet).filter(k => k !== 'type').length : 0, logoSet: f.logoSet ? Object.keys(f.logoSet).filter(k => k !== 'type') : [],
    spotlightSets: (f.spotlightSets || []).map(s => s && s.name), planeSets: (f.planeSets || []).map(s => s && s.name), children: len(f.children),
    visibilityGroups: ((f.visibilityGroupSet && f.visibilityGroupSet.visibilityGroups) || []).map(g => (g && g.str) || g), defaultPattern: f.defaultPattern || null }; }
function raceSummary(r){ if (!r) return null; const d = r.damage || {};
  return { name: r.name, booster: !!r.booster, damage: Object.keys(d).filter(k => k !== 'type').map(k => k + (Array.isArray(d[k]) ? '[' + d[k].length + ']' : '')) }; }
function layoutSummary(l){ if (!l) return null;
  return { name: l.name, placements: (l.placements || []).filter(Boolean).map(p => ({ name: p.name, hull: p.descriptor && p.descriptor.hull, faction: p.descriptor && p.descriptor.faction, race: p.descriptor && p.descriptor.race, isInstanced: !!p.isInstanced, isShared: !!p.isShared, distribution: p.distribution && p.distribution.type ? p.distribution.type.replace('EveSOFDataHullExtensionPlacementDistribution', '') : null, locatorSetName: p.locatorSetName || null, isAGroup: !!p.isAGroup })) }; }
// a DNA string as EveSOFDNA::Setup reads it: hull[;hull]:faction:race[:cmd?arg;arg]*
function parseDna(dna){ const parts = dna.split(':'); if (parts.length < 3) throw new Error('DNA needs hull:faction:race: ' + dna);
  const commands = {}; parts.slice(3).forEach(p => { const [cmd, args] = p.split('?'); commands[cmd] = (args || '').split(';').filter(Boolean); });
  return { dna, hulls: parts[0].split(';'), faction: parts[1], race: parts[2], commands }; }

function scanGame(g){
  const SOF = path.join(g.root, SOF_REL); if (!fs.existsSync(SOF)){ console.error(g.label + ': SOF data folder not found, skipped: ' + SOF); return null; }
  const idx = {}; ['hulls', 'factions', 'races', 'layouts', 'materials'].forEach(k => idx[k] = redIndex(path.join(SOF, k)));
  const load = (kind, name) => { const f = kind ? idx[kind][String(name).toLowerCase()] : path.join(SOF, name + '.red'); if (!f || !fs.existsSync(f)) return null; return parseRed(fs.readFileSync(f, 'utf8')); };
  const examples = g.dnas.map(dna => { const d = parseDna(dna); const hulls = d.hulls.map(h => load('hulls', h)); const faction = load('factions', d.faction), race = load('races', d.race);
    const missing = []; d.hulls.forEach((h, i) => { if (!hulls[i]) missing.push('hull ' + h); }); if (!faction) missing.push('faction ' + d.faction); if (!race) missing.push('race ' + d.race);
    const layouts = (d.commands.layout || []).map(n => { const l = load('layouts', n); if (!l) missing.push('layout ' + n); return layoutSummary(l); }).filter(Boolean);
    return { dna, hullNames: d.hulls, factionName: d.faction, raceName: d.race, commands: d.commands, missing, hulls: hulls.map(hullSummary).filter(Boolean), faction: factionSummary(faction), race: raceSummary(race), layouts }; });
  // survey of every hull: which sections exist, how often
  const sections = {}, categories = {}, buildClasses = {}, geometryExt = {}; let parsed = 0, sof6 = 0, skinned = 0; const failed = [];
  for (const f of Object.values(idx.hulls)){ let h; try { h = parseRed(fs.readFileSync(f, 'utf8')); } catch (e) { failed.push(path.basename(f)); continue; } parsed++;
    if (h.sof6) sof6++; if (h.isSkinned) skinned++; categories[h.category || '?'] = (categories[h.category || '?'] || 0) + 1; const bc = BUILD_CLASSES[h.buildClass || 0]; buildClasses[bc] = (buildClasses[bc] || 0) + 1;
    if (h.geometryResFilePath){ const x = (path.extname(h.geometryResFilePath) || '?').toLowerCase(); geometryExt[x] = (geometryExt[x] || 0) + 1; }
    for (const k in h){ const v = h[k]; if (k === 'type' || k === '__bluemetadata__') continue; if (Array.isArray(v) ? v.length : (v && typeof v === 'object') ? Object.keys(v).length : v) sections[k] = (sections[k] || 0) + 1; } }
  const survey = { hulls: parsed, failed, sof6, skinned, sections, categories, buildClasses, geometryExt,
    factions: Object.keys(idx.factions).length, races: Object.keys(idx.races).length, layouts: Object.keys(idx.layouts).length, materials: Object.keys(idx.materials).length };
  const generic = load('', 'generic'); const genericSummary = generic ? { areaShaders: len(generic.areaShaders), decalShaders: len(generic.decalShaders), materialPrefixes: len(generic.materialPrefixes), variants: len(generic.variants), visibilityGroups: len(generic.visibilityGroups), hullCategories: len(generic.hullCategories), areaShaderLocation: generic.areaShaderLocation, decalShaderLocation: generic.decalShaderLocation, shaderPrefixAnimated: generic.shaderPrefixAnimated } : null;
  console.log(g.label + ' — examples: ' + examples.map(e => e.dna + (e.missing.length ? '  (missing: ' + e.missing.join(', ') + ')' : '')).join(' · '));
  console.log(g.label + ' — hulls surveyed: ' + parsed + (failed.length ? ' · failed to parse: ' + failed.length + ' (' + failed.slice(0, 5).join(', ') + ')' : '') + ' · factions ' + survey.factions + ' · races ' + survey.races + ' · layouts ' + survey.layouts + ' · materials ' + survey.materials);
  return { id: g.id, label: g.label, sof: SOF_REL, workspace: g.root.replace(/\\/g, '/'), geometry: g.geometry, examples, survey, generic: genericSummary };
}
const games = GAMES.map(scanGame).filter(Boolean);
if (!games.length){ console.error('no workspace found'); process.exit(1); }

// flow titles for the page's links into the control-flow explorer (its audit module exports the FLOWS literal)
// … and the ref the explorers link GitHub to (the tag the engine source equals), so this page's source links match theirs
let flowTitles = {}, cfRef = null; try { const cf = require('../controlflow/audit.js'); (cf.FLOWS || []).forEach(f => flowTitles[f.id] = f.title); cfRef = cf.REF; } catch (e) { console.error('control-flow flows not readable: ' + e.message); }
const out = { repo: 'carbonengine/trinity', ref: cfRef && cfRef !== '(unknown)' ? cfRef : ref, generated: new Date().toISOString().slice(0, 10), games, flowTitles };
if (argv.includes('--json')) fs.writeFileSync(OUT_JSON, JSON.stringify(out, null, 1));
if (argv.includes('--write')){ if (!fs.existsSync(HTML)){ console.error('page not found: ' + HTML); process.exit(1); } const html = fs.readFileSync(HTML, 'utf8');
  const re = /const SHIPDATA = [\s\S]*?;\s*\/\* end SHIPDATA \*\//; if (!re.test(html)){ console.error('no SHIPDATA block in the page'); process.exit(1); }
  fs.writeFileSync(HTML, html.replace(re, () => 'const SHIPDATA = ' + JSON.stringify(out) + '; /* end SHIPDATA */')); console.log('wrote SHIPDATA into ' + path.relative(ROOT, HTML)); }
