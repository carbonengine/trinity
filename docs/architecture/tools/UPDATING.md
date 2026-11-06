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
and for every entry a runnable example plus where the Frontier Python code uses it. Generated in three steps:

```
node docs/architecture/tools/pyapi/scan-pyapi.js --json                                 # exposure macros → pyapi.json (input of the next step)
node docs/architecture/tools/pyapi/scan-usages.js C:/Perforce/christophv-wfh_streams    # call sites in the Frontier Python workspace → usages.json
node docs/architecture/tools/pyapi/scan-pyapi.js --write                                # splice `const API = …` (with usages.json) into the HTML
```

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

**--workspace** (default `C:/Perforce/christophv-wfh_streams` when present) reads `packages/trinity/_singletons.py`,
`__init__.py`, `_trinity.py`, `renderJobUtils.py` and `renderJob.py` for the singletons and helpers. **--stub** (default
`<workspace>/packages/stubgen/stubs/_trinity_dx12_internal_stub.py`, a stub generated from the running module)
cross-checks the scan; the page's overview reports what is present on one side only. At v8.0.0 the stub-side extras are
the registered enums (listed as enums here), the five exception classes and one chooser-backed enum; `EveVolumeObject`
is in the sources but not in the stub's build; the remaining member-level differences are platform guards (`#if
__APPLE__` / `_WIN32`), `__init__` entries the stub omits, and attributes newer than that build.

`scan-usages.js` walks the workspace's eve, carbon, packages, platformtools and evemark trees (vendor excluded; the
workspace is Perforce and is read locally, never through p4) and records per name the count, the number of files and a
few excerpts with the hit line: `trinity.<Class>` references, `trinity.<fn>(` calls, `.<method>(` calls (by name, so a
name shared by several classes shows the same sites on each, flagged in the page), `.<attr>` reads for attribute names
unique to one class and at least 6 characters long, and the package helpers. `usages.json` is kept next to the script so
the page can be regenerated without the workspace. Excerpt links are `file:///` links into the workspace.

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
