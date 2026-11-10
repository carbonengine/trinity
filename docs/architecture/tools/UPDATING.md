# Updating the Trinity Architecture Explorer

`../trinity-architecture-explorer.html` is a self-contained interactive map of the Trinity engine. Its **behaviour**
(layout, packing, interactions, code viewer) is source-agnostic and never needs touching. Its **data** — which classes
exist, how they relate, what each does — is a **hand-curated snapshot** pinned to a source tag. When the engine changes
(renames, refactors, moves, removals, new subsystems), the data must be updated. These tools make that a *diff you act
on* instead of a manual re-read of the whole codebase.

> The explorer fetches source **live from GitHub at a pinned tag** (`REPO`/`REF` near the bottom of the HTML — currently
> `carbonengine/trinity` @ `v8.0.0`, also shown in the header version badge). The map and the fetched code are only
> mutually consistent at that tag. **Bumping `REF` without updating the data will make them mismatch** — do both.

## What's automatic vs. manual

| Part | On a source change |
| --- | --- |
| Layout / packing / interaction / code-viewer JS | nothing — source-agnostic |
| Code shown in the viewer | bump `REF` (one constant + the badge) → follows the new tag |
| `SUBSYS` (key classes, edges, deps, one-line summaries) | **manual**, guided by `audit.js` |
| `MORE` (full class enumeration: name/kind/bases) | **manual** curation; `regen-more.js` gives a raw candidate |
| `DETAIL` (long descriptions), `GROUPERS`, `LAYERS`, purposes, `HIDE_BASES` | **manual** (editorial) |
| `DECL_FILE` (declaring-file map for the code viewer) | **regenerated** by `build-declmap.js` |

`MORE` is a *curated subset* with *simplified* base lists (framework mixins in `HIDE_BASES` are omitted). It cannot be
faithfully auto-generated — the tools detect drift and produce candidates; a human still decides what to show.

## Routine update after code changes

> **Audit the SAME source you pin.** Every tool scans your **local working tree** (`git ls-files` + reads files on
> disk), *not* the pinned `REF` tag. So before auditing, make the working tree match the tag you're about to pin:
> either `git checkout <tag>` (then run the tools), or confirm they're equivalent with
> `git diff <tag> HEAD -- trinity/ trinityal/` (empty = the engine source is identical, so auditing HEAD is valid for
> that tag — this was the case for v4.0.1→v4.0.2 and for the v8.0.0 update). If they differ and you don't reconcile, the audit can report
> "clean" while the map actually mismatches the code the explorer fetches. Also make sure the tag is **pushed to
> GitHub** (`carbonengine/trinity`) — the code viewer fetches raw files at `REF`, so an unpushed/branch ref 404s.

1. **Bump the version.** In the HTML, set `REF` (search `const REF`) and the header badge `href`/text to the new tag.
2. **Audit drift:** `node docs/architecture/tools/audit.js`. Work top-down through its sections (each says the action):
   1. *Renamed / removed nodes* → rename or delete them in `SUBSYS` / `MORE`.
   2. *Uncovered shared-zone types* → a new file under `trinity/Eve`, `trinity/Include`, or flat `trinity/*` the
      classifier can't place; add it to `overrides.json` (or a `classOverride`) **if** you want it shown.
   3. *Dead / moved `DECL_FILE`* → fixed by step 5.
   4. *Renamed / removed base types* → fix the base name in the affected rows.
   5. *Dangling edges* → the edge/dep points at a class that no longer exists; fix or remove it.
   6. *New candidate classes* (informational) → source types not shown; add any worth surfacing (see `regen-more.js`).
3. **Review what the audit cannot see** (next section) for every subsystem whose files changed between the tags.
4. **Re-teach the classifier** if you added classes in a shared zone: `node docs/architecture/tools/gen-overrides.js
   --write`, then re-run the audit (§2 should no longer list the files you curated).
5. **Refresh the code-viewer file map:** `node docs/architecture/tools/build-declmap.js --write`.
6. **Verify:** open the HTML, drill into a couple of changed subsystems, open a code view (check the tab + line jump).

## What the audit cannot see

`audit.js` checks **names**: that curated classes, MORE bases and edge endpoints still exist in source. It does not
read meaning. A clean audit can still hide:

- **Wrong `h` (holds) lists** — e.g. a class listed as holding a type it only takes as a parameter or reaches through
  a singleton. Check the members in the header.
- **Wrong edge kinds** — `comp` (owned / held by value or strong pointer) vs `use` (parameter, raw pointer, transient).
- **Untrue `p` / `DETAIL` / `purpose` / `deps` text** — behaviour changes (a removed feature, a moved responsibility)
  leave the names intact. Every `deps` reason should name something the subsystem actually includes or uses.
  A quick cross-check is to map every `#include` of a subsystem's files to the subsystem owning the header and diff
  that against `deps`. Expect a few include-only hits (a header included but none of its symbols used — not a
  dependency) and false negatives for `trinityal` (backend headers share names across DX11 / DX12 / Metal).
- **Names that resolve to something else** — a curated name that exists only as a file name, a forward declaration
  or a `using` alias passes the name check (the audit also accepts any file basename). Several such entries were found
  in the v8.0.0 update (`TriRenderBatch`, `TriSequencer`, `IUILib`, `Tr2ConstantBuffer`).
- **Dead or misleading rows** — a `MORE` row whose name is also a key class of the same subsystem is never drawn
  (`combined()` drops it), so keep each name in one place. A class listed in two subsystems resolves to the first one
  in `SUBSYS` order for search and ghost labels, and `gen-overrides.js` assigns it to its first `MORE` subsystem, then
  its first `SUBSYS` one.
- **Isolated or ghost nodes** — a key class with no `comp`/`use` edge floats alone in the key view, and an edge or base
  naming a type that no subsystem lists becomes a ghost without a subsystem. A key class whose only bases are in
  `HIDE_BASES` gets no inheritance arrow either (the `Blue` view is the exception: it draws those bases). Opening every
  subsystem in both modes and listing ghost nodes without a `classToSub` entry finds these quickly.

How inheritance is drawn matters when fixing these: the detail view draws **inheritance arrows from each class's
`b` list** (minus `HIDE_BASES`), and **composition / use arrows from the `edges` list**. `inh` entries in `edges` are
not drawn there, so a wrong base must be fixed in `b`. In practice the reliable method is: diff each subsystem's
files between the old and new tag (`git diff --name-status <old> <new> -- trinity/ trinityal/`), then re-read the
headers of every changed key class and every new type.

## Handling specific changes

- **Class renamed** — update its name everywhere in `SUBSYS`/`MORE` (audit §1/§4/§5 point at every stale reference).
  If it lived in a shared zone, also update its key in `overrides.json`.
- **Class removed** — delete its `MORE` row / `SUBSYS` class entry and any edges to it (audit §1/§5).
- **Class moved to another file** — no data change needed; just rerun `build-declmap.js --write` (audit §3).
- **New class worth showing** — add a `MORE` row (and a `SUBSYS` entry + `DETAIL` if it's a key class). If it's in a
  shared zone, add it to `overrides.json` first so it classifies. `regen-more.js` gives ready-made rows to adapt.
- **New / removed subsystem** — add/remove its entry in `SUBSYS` (id, label, layer, purpose), its `MORE` key, and a
  `dirRules` entry in `subsystem-map.js` (if it maps to a directory) or `overrides.json` entries (if it shares a zone).

## Tools

All are plain Node, read-only unless a `--write` flag is passed; run from the repo root. Transient outputs are written
next to the scripts with a leading `_` (git-ignored).

| Script | Purpose |
| --- | --- |
| `audit.js` | Report drift between the curated data and current source (the main tool). Read-only. |
| `build-declmap.js [--write]` | Regenerate `DECL_FILE`. `--write` splices it into the HTML; otherwise writes `_declmap.txt`. |
| `regen-more.js [Subsystem]` | Emit a **raw candidate** `MORE` from source (`_regen-more.txt`) for bootstrapping/bulk review. Not a drop-in — it over-lists bases and includes uncurated types. |
| `gen-overrides.js [--write]` | Rebuild `overrides.json` from the curated data after you've hand-assigned new shared-zone classes. Files that declare no curated type (per-platform `TriDevice*.cpp`, helper-only headers, dead headers) are mapped by hand in `subsystem-map.js` `pinnedFiles` and merged in (a curated assignment wins). |
| `explorer-lib.js` | Shared helpers (parse the HTML data blocks, scan source for type definitions and named namespaces, classify a file→subsystem). The type scanner blanks comments and string / raw-string literals and skips `#define` bodies (including continuation lines), so commented-out code, embedded shader text and macro templates are not taken as definitions. Types generated by a macro whose first argument is the type name are found through `defMacros` in `subsystem-map.js` (`SOCKET_PARAM_DECLARE`, `SOF_PARAM_DECLARE`). |
| `subsystem-map.js` + `overrides.json` | The classifier config: directory rules for the clean subsystems, per-file / per-class overrides for the shared zones, and `externalTypes`. |

`externalTypes` (in `subsystem-map.js`) lists names the data references that are **defined outside tracked trinity
source** — carbon-math value types, Blue / BlueExposure interfaces, external audio-API interfaces, `cmf::` types. The
audit never flags these, so keep the list honest: add a name only after confirming it is external, and never add a
name to silence the audit — a stale entry hides a real rename. Named C++ namespaces in trinity (e.g. `PostProcessBlur`,
`Tr2RenderContextEnum`) are recognised by the audit and do not belong on the list.

## How classification works

Most subsystems map straight from a directory (`trinity/<X>` → `<X>`, `trinityal/` → `trinityal`, `shadercompiler/` →
`ShaderCompiler`, the offline effect compiler; test directories are excluded everywhere). Two zones hold
classes for several subsystems and are resolved per file/class via `overrides.json`:

- `trinity/Eve/**` → **Eve-Objects / Eve-Children / Eve-Support**
- flat `trinity/*.h|.cpp` and `trinity/Include/**` → **Core-Math / Core-Render / Core-Geometry / Core-Animation**
  (plus a few Curves/Shader/Interior/Sprite2d interfaces that live in `Include`)

`classify(name, file)` = `classOverrides[name]` → `fileOverrides[basename]` → directory rule → `null`. A `null` in a
shared zone is what audit §2 flags: teach it by curating one of its types and rerunning `gen-overrides.js`, or, for a file
with no type worth showing, by adding its basename to `pinnedFiles` in `subsystem-map.js` (hand edits to `overrides.json` are
overwritten by the next `gen-overrides.js --write`). The `Blue` subsystem is an external framework and is intentionally not scanned.

## Dependency matrix (`docs/architecture/trinity-dependency-map.html`, added 2026-11-05)

A third page: the 26 subsystems in their 5 layers with **measured** dependencies as a dependency structure matrix (row =
depends, column = depended on; blue = towards a lower layer, red = upward, amber = same layer; a layered node-link map was
tried first and dropped as unreadable). The five layers
are these pages' own reading of the engine, not a documented Trinity design rule, so an upward edge is "against the
layer order", never a "violation" — it may just as well mean the layer assignment should move. The data is generated,
not curated:

```
node docs/architecture/tools/deps/scan-deps.js            # summary only (upward pairs, mutual pairs, curated-vs-measured drift)
node docs/architecture/tools/deps/scan-deps.js --write    # also splices `const DEPS = …` into the HTML (run after a REF bump)
```

Three measures, switchable in the page header (type references is the default). **#include edges** count every `#include` in a tracked source whose target
file the classifier (`subsystem-map.js` + `overrides.json`, so exactly the explorer's own file → subsystem map; a
`X_Blue.cpp` shim counts for X's subsystem) puts in another subsystem; Blue headers (`<IBlue*.h>`, `<Blue*.h>`, …) count
towards the Blue pseudo-subsystem; `StdAfx.h` is skipped. That skip is the measure's blind spot: trinity gets TrinityAL
and most Blue headers through the precompiled header, so HAL / Blue edges barely register there. **type references**
count mentions of type names defined in another subsystem (from `scanDecls`, names defined in exactly one subsystem,
generic nested names such as `Type` / `Entry` / `Attribute` excluded, ShaderCompiler's types only from subsystems that
include one of its headers because its `Vector4` shadows the math type) and see through the precompiled header. The
scanner's summary also lists curated `deps` of the explorer that have no measured include behind them (mostly Blue /
trinityal, i.e. the PCH blind spot) and measured pairs with ≥ 5 includes the curation lacks — review those when
re-syncing `SUBSYS`. **flow hand-offs** is the runtime measure: every codeable step of the control-flow explorer's 91 flows is
placed in a subsystem (the class named in its `fn` when the architecture catalogue knows it, else the file its anchor
resolves to via the control-flow audit's own resolver, else the flow's subsystem tag), and each activity edge /
consecutive sequence message between steps of different subsystems counts one hand-off; the panel links each pair's
flows into the control-flow explorer and lists the flows through a subsystem. `tools/controlflow/audit.js` is therefore a
module too (exports FLOWS / resolve / loadFiles; the report still runs when executed directly). Unclassified files (a dozen flat `trinity/*` helpers: StdAfx, version, resource.h, …) and unresolved
includes (vendor / generated headers) are listed in the page's start panel, not drawn.

## Python API surface (`docs/architecture/trinity-python-api.html`, added 2026-11-05)

A fourth page: everything Trinity exposes to Python, grouped by subsystem — classes with their attributes (member, type,
flags R / W / P persisted / N notify / H hidden / E enum, doc), properties, methods, mapped interfaces and the exposure
inherited through `EXPOSURE_CHAINTO`, the module-level `MAP_FUNCTION`s, the registered enums, the
`BLUE_DEFINE_EXCEPTION`s, the singletons and helpers of the `trinity` Python package (`trinity.device`, `trinity.Load` …),
and for every entry a runnable example plus where the game code uses it. A switch in the header picks the game:
**Frontier** or **EVE**, each from its own Perforce workspace. Generated in four steps:

```
node docs/architecture/tools/pyapi/scan-pyapi.js --json                     # exposure macros → pyapi.json (input of the next steps)
node docs/architecture/tools/pyapi/scan-usages.js C:/Perforce/christophv-wfh_streams --game=frontier                                  # → usages-frontier.json
node docs/architecture/tools/pyapi/scan-usages.js C:/Perforce/christophvlad_remote/eve/branches/development/MAINLINE --game=eve      # → usages-eve.json
node docs/architecture/tools/pyapi/scan-pyapi.js --write                    # splice `const API = …` (both games) into the HTML
```

The workspaces default to those two paths (`--frontier`, `--eve` to override; a workspace not on disk is left out and the
page shows one game). Frontier is the base game: its `packages/trinity` gives the singletons and helpers, and the
hand-written examples are written for it.

`scan-pyapi.js` reads every tracked .cpp for `EXPOSURE_BEGIN( Class, doc ) … EXPOSURE_END() / EXPOSURE_CHAINTO( Parent )`
blocks and the `MAP_*` macros inside them (argument order per carbon-blueexposure's BlueExposureMacros.h /
BlueExposureMacrosPython.h / BlueRegistration.h), blanking comments but keeping and concatenating string literals. Local
helper macros of a shim (`SOCKET_PARAM_EXPOSE_TO_BLUE`, `VOLUME_ATTRIBUTE_DEFINE`, `COLOR_DEFINE` …) are expanded
textually with `#param` stringizing and `##` pasting, and their template bodies blanked; attribute names taken from a
chooser table (`XChooser[TYPE_Y].mKey`) are resolved to that table entry's label. Classes are placed with the architecture
explorer's classifier (`X_Blue.cpp` → X's subsystem).

**Signatures** for the snippets come from the C++ declaration of the wrapped function (own header, then the chained-to
classes' and mapped interfaces' headers; `Be::OptionalWithDefaultValue<T, v>` and `= default` mark optionals), from the
`PyArg_ParseTuple` format string for raw `PyObject*` functions, and from the docstrings' `:param` / `:type` / `:rtype`
lines — which is what the live module itself reports as the signature, so docstring names win when the counts agree.
Types are rendered the Python way (str / int / float / object, XPtr → X, enums as `trinity.<Enum>` with defaults as
`trinity.<Enum>.<VALUE>`). Each method and function gets a runnable **example**: imports, how to obtain the receiver
(`trinity.X()`, a package singleton such as `trinity.device`, or an existing instance), one line per argument with a value
of the right type or a constructed exposed class, the call, and the result; attributes and properties get a two-line
read / write snippet. Every snippet has a copy button.

The base workspace's `packages/trinity/_singletons.py`, `__init__.py`, `_trinity.py`, `renderJobUtils.py` and
`renderJob.py` give the singletons and helpers; its module stub (`packages/stubgen/stubs/_trinity_<api>_internal_stub.py`)
only supplies attribute types the headers lack and the module-level instances (`trinity.settings`, `fontMan`,
`textureAtlasMan`).

**Build conditions.** Some exposures sit inside an `#if` in their `_Blue.cpp` and exist only in builds where it holds. The
scanner records, per class, member, module function and enum, the condition of the enclosing `#if` / `#ifdef` / `#ifndef`
/ `#elif` / `#else` branches (`condLines` in `scan-pyapi.js`; the `BLUE_WITH_PYTHON` guard around whole shims is left out),
and the page tags each one: `only with WITH_GRANNY` (10 at v8.0.0: `SaveToGranny`, the `TriGrannyRes` track functions,
`GrannyRayIntersection`, `GetGrannyProductVersion`), `macOS only` / `Windows only` (the `Tr2MainWindow` IME and message
hooks, the remote-sync steps), `only with GSTATE_ENABLED` (three whole classes), `compiled out (#if 0)`
(`DebugCountMipSkipOwners`) and two more flags. Each game's known build flags live in `examples/_games.json` under
`flags` — only flags with evidence: `WITH_GRANNY` is on in EVE's build and off in Frontier's, `PY_MAJOR_VERSION` is 2 for
EVE's client and 3 for Frontier's. A condition those flags make false gets `· not in <game>`, and an example that uses
such an entry gets a note in that game. Platform conditions and unknown flags get no verdict.

What a game's *build* exposes beyond that is not marked. Neither the module stubs nor the Trinity binaries in the
workspaces describe it reliably: both stubs lag their binaries, the Frontier binaries are Windows builds (so every
`__APPLE__` exposure is absent from them), and EVE's checked-in binaries are older than its Python — EVE runs the
`eve-trinity` build its `carbon.json` pins, installed by `updateBinaries.py`, of which no copy is on disk. The scanner
still prints, per game, whether the workspace's binaries contain every Trinity class that game's Python uses. To compare
EVE's fork with these sources, scan the `eve-trinity` sources at the pinned commit with the same macro scanner.

**Enums.** Most enums are registered with `BLUE_REGISTER_ENUM_EX( …, ENUM_REG_ENUM_OBJECT_ON_MODULE )` and are reached as
`trinity.<Enum>.<VALUE>` (the chooser labels). Plain `BLUE_REGISTER_ENUM` uses `ENUM_REG_VALUES_ON_MODULE`: each value
becomes a module constant, `trinity.RJ_DONE`, and there is no `trinity.RENDERJOB_STATUS` (carbon-blueexposure
BlueRegistration.h, BlueRegistrationPython.cpp). The scanner records `onModule` / `asObject` per enum, spells values
accordingly, and the validator rejects `trinity.<Enum>` for the 13 values-on-module enums.

**Examples per game.** `examples/_games.json` lists, per game, exact text replacements that make a Frontier example use
that game's ship (EVE: the Rifter `mf4_t1:minmatarbase:minmatar`), turret and resources (EVE's `.gr2` animations), and the
resource paths the examples write or deliberately miss. After the replacements each example is checked against the game:
`res:/` paths against the workspace's res mount (`carbon/client/res`, `carbon/common/res`, `eve/client/res`,
`eve/common/res`; an `.fx` resolves to its compiled `graphics/effect.dx*/…/*.sm_*`, see `tools/pyapi/res-index.js`), DNA
hulls / factions / races against its SOF data, and names against the build conditions above. What does not hold shows
under the example as a note for that game.

`scan-usages.js` walks the workspace's eve, carbon, packages, platformtools and evemark trees (vendor excluded; the
workspace is Perforce and is read locally, never through p4) and records per name the count, the number of files and a
few excerpts with the hit line: `trinity.<Class>` references, `trinity.<fn>(` calls, `.<method>(` calls (by name, so a
name shared by several classes shows the same sites on each, flagged in the page), `.<attr>` reads for attribute names
unique to one class and at least 6 characters long, and the package helpers. `usages-<game>.json` is kept next to the
script so the page can be regenerated without the workspaces. Excerpts show the workspace-relative
path as text; neither the page nor the JSON files record where the workspace is on disk.

**Example values.** Every line of an example is valid Python. Argument and attribute values are chosen by type: numbers
and strings get literals, vectors `(0.0, 0.0, 0.0)`, quaternions / colours `(0.0, 0.0, 0.0, 1.0)`, matrices the 4×4
identity tuple, lists `[]`, callbacks `lambda *args: None`, enums their first enumerator (from the chooser table named
in `BLUE_REGISTER_ENUM_EX`, else from the stub's enum class), exposed concrete classes `trinity.X()`, singletons
`trinity.device` etc., and an interface or abstract class the most-used concrete class that maps it or chains to it (the
comment lists alternatives). Attribute types missing from the header come from the stub (own class, then the chained
classes and interfaces). Only when nothing can be derived does a value become `None` with a `TODO` comment (about 4 % of
the 6600 snippets at v8.0.0, mostly raw `PyObject*` arguments); a method with no findable declaration gets a call with
no arguments and a TODO pointing at the real uses below it.

**Hand-written examples.** The page shows, per class, method, module function and package helper, a short worked example
in the style of Unity's script reference: one meaningful action on the objects a user has (the current scene through
`trinutils.sceneutils.FindScene()`, `trinity.device`, `trinity.mainWindow`, a ship built with `trinity.EveSOF`), with
its effect visible and a `# change: …` comment on the line meant to be edited. They live in
`docs/architecture/tools/pyapi/examples/<Subsystem>.json` (`classes[].usage`, `classes[].methods[].example` or `null` +
`why`, optional `attributes[].example`, and `functions[]` / `helpers[]` in `_module.json`); `scan-pyapi.js --write`
merges them, and whatever has no hand-written example is shown as a **call shape** (generated from the signature) and
labelled as such, never as an example. An `example` / `usage` may also be a list of `{"title", "code"}` when each item
has its own reader — the client vs the Graphite console (the `EveSpaceScene` picks, `EveSpaceSceneRenderDriver`), or a
constructor's documented overloads (`Tr2HostBitmap`, `TriTextureRes`) — and the page then shows one titled block per item
(the rules are in `tools/pyapi/EXAMPLES.md`). Check them with
`node docs/architecture/tools/pyapi/validate-examples.js` (after `scan-pyapi.js --json`): names must exist, no
placeholders, no f-strings, no explicit `__init__` calls, no construction of abstract / interface / singleton classes,
at most 14 lines, the method must be called (each item of a list is checked on its own and needs a title). Calls on the
Python render-job wrappers (`renderJob.py`, `sceneRenderJobBase.py`, `sceneRenderJobSpace.py`, `renderjobs.py`:
`ScheduleRecurring`, `GetSwapChain`, `FindByName` …) are accepted. The usage references ("N uses in M files") are a
separate section and never stand in for an example.

## Ship composition (`docs/architecture/trinity-ship-composition.html`, added 2026-11-06)

A fifth page: what a ship is made of, as a tree of instances rather than classes. A strip at the top shows the build
from DNA string to the per-frame engine work; the tree lists every part a space object can have, in the order
`EveSOF::BuildFromDNA` creates them, then what the client's Python attaches and what the engine makes at runtime. Each
part says which class it is, where it lives (the Python attribute), what makes it (with a GitHub link to the line), the
flows and subsystems it belongs to, and any engine issue found while tracing it. A switch in the header picks the game:
**Frontier** or **EVE** ship different SOF data from different Perforce workspaces. Counts are per example ship of the
selected game, read from its SOF data; a survey at the bottom counts which hull sections are common across that game's
hulls. Counts follow the factory: a hull uses either the SOF5 lists (`children`, `banners`, hull animations) or the SOF6
ones (`childSets`, `bannerSets`), chosen by the first hull's `sof6` flag, never both — several EVE hulls carry both.

Two kinds of data, maintained differently:

- **`SHIPDATA`** (generated): per game, the example ships and the hull survey.
  ```
  node docs/architecture/tools/ship/scan-ship.js --write                  # both games, default workspaces and examples
  node docs/architecture/tools/ship/scan-ship.js --frontier <workspace> --eve <workspace> --write    # other workspaces
  node docs/architecture/tools/ship/scan-ship.js --dna "eve=<hull>:<faction>:<race>[:layout?<name>]" --write   # other examples for one game (repeat --dna)
  ```
  Default workspaces: Frontier `C:/Perforce/christophv-wfh_streams`, EVE
  `C:/Perforce/christophvlad_remote/eve/branches/development/MAINLINE`; a workspace that is not on disk is skipped and the
  page shows only the other game. In both, `scan-ship.js` parses the text `.red` files under
  `eve/client/res/dx9/model/SpaceObjectFactory/` (`hulls/`, `factions/` including Frontier's `factions/corporations/`,
  `races/`, `layouts/`, `generic.red`) with the small YAML-subset parser `tools/ship/redyaml.js` (it handles wrapped
  quoted paths, nested lists across lines and `&ID` / `*ID` anchors, which some EVE hulls use); `data.red` is the bundle
  the engine actually loads (`sofService.py`), built from the same files. Every file of both workspaces parses; the
  audit warns when a hull no longer does. The defaults come from each workspace's graphic IDs export
  (`eve/autobuild/staticData/Export/graphicIDs.yaml`: `sofHullName` / `sofFactionName` / `sofRaceName` / `sofLayout`; the
  client writes a layout as `layout?<name>`): for Frontier a cruiser, a frigate and a station with a layout; for EVE the
  Rifter, the Apocalypse and an Angel pirate outpost with a layout. Frontier hulls point at CMF `.cmf` geometry, EVE hulls
  at Granny `.gr2` (EVE builds with `WITH_GRANNY`). The page's GitHub ref comes from the control-flow explorer's `REF`.
- **`PARTS` and `PIPE`** (hand-curated in the HTML, like the control-flow explorer's flows): each part has an `origin`
  (`data` / `sof` / `client` / `engine`), `cls`, `attr`, `desc`, `by`, an `at` anchor with `file` and `line`, `flows`,
  `subs`, optional `notes`, a `count` key naming one of the page's `COUNTS` functions, and where the games differ
  `games: { frontier, eve }` (a note per game) or `only: ['frontier']` (the part exists in that game only; the client's
  `customShaderData`). The client parts were traced in Frontier and checked against the EVE client: the load, assemble,
  turret and booster paths are the same; collision sparks, the cloak placeholder, `customShaderData` and the
  microwarpdrive booster tweak are Frontier only. The traced sources were
  `EveSOF.cpp` (every `Setup*` function, `CreatePlacement`, `BuildChild`), `EveSpaceObject2.cpp` (`Initialize`, the update,
  visibility and batch paths), and the client's `spaceObject.py`, `ship.py`, `turretSet.py` and effect scripts.

After engine changes run

```
node docs/architecture/tools/ship/audit.js
```

It checks that every `at` anchor is still on its recorded line (and names the new line when the code moved), that every
class exists (exposed to Python, in the declaration map, or declared in the source, Blue interfaces included), that every
flow and subsystem link resolves, that every `count` key and game id exists, and that no game's example data has a
missing hull, faction, race or layout. When `BuildFromDNA` gains or loses a `Setup*` step, add or remove the part by
hand; when the client code of one game changes, check the `games` / `only` notes of the client parts.

## Code treemap (`docs/architecture/trinity-code-treemap.html`, added 2026-11-06)

A sixth page: where the code is. Every git-tracked source file (C / C++ / Objective-C++, HLSL and Metal shaders, the
shader compiler's `.y` grammar and its few Python files) is counted and drawn as a zoomable squarified treemap: layer →
subsystem → folder → file, coloured by layer. Click a tile to zoom in, the background or a breadcrumb to go up; the URL
hash keeps the zoom (`#scene%2FEve-Objects`). The panel ranks layers, subsystems, folders and the largest files of the
node in view, with GitHub links at the explorers' ref. Regenerate after code changes:

```
node docs/architecture/tools/treemap/scan-treemap.js --write
```

Lines are split into code, comment-only, blank and **data**: a code line holding nothing but numeric literals, commas,
braces and signs counts as data (the 30 600-line font bitmap in `TriDebugTextRendererBitmaps.h`, the FidelityFX shader
blobs in `trinityal/include/upscaling`, the DX12 bytecode tables in `trinityal/dx12/Utilities.cpp`, the DXT test
images). The default size, code lines, leaves data out; the size selector adds it back, or uses all lines or files.
Files are placed with the architecture explorer's classifier (`tools/subsystem-map.js`); what it leaves out goes to three
groups outside the layer model — Shaders (the `shaders/` tree), Engine glue (precompiled header, module entry, version
and resource headers, the stub FidelityFX denoiser) and Tests (`tests/` folders). A subsystem or group with a single
folder skips the folder level. No hand-curated data: rerunning the scanner is the whole maintenance.
