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
