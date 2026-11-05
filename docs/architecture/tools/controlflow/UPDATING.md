# Updating the Trinity Control-Flow Explorer

`../../trinity-controlflow-explorer.html` is a self-contained interactive map of Trinity's **runtime control flow** —
91 flows drawn as activity + sequence diagrams, each node/message double-clickable to jump to the exact source line.
Its **behaviour** (the two renderers, focus/selection, search, the GitHub code viewer + `cv*` symbol resolver) is
source-agnostic and never needs touching. Its **data** — the `FLOWS[]` array — is a **hand-curated, source-traced
snapshot** pinned to a tag. When the engine changes (renames, moved code, removed files, new subsystems), the anchors
drift and must be re-checked. `audit.js` makes that a *list you act on* instead of re-reading every flow.

> The explorer fetches source **live from GitHub at a pinned tag** — `const REPO='carbonengine/trinity', REF='v8.0.0'`
> near the top of the `<script>` (also the header version badge). The diagram and the fetched code are only mutually
> consistent at that tag. **Bumping `REF` without re-auditing will mismatch them** — do both.

## What's automatic vs. manual

| Part | On a source change |
| --- | --- |
| Renderers, focus/selection, search, code-viewer + `cv*` resolver | nothing — source-agnostic |
| Code shown in the viewer | bump `REF` (one constant + the badge `href`/text) → follows the new tag |
| `FLOWS[]` node/edge structure, purposes, `detail`, `note` | **manual** (editorial) |
| Node **anchors** (`fn` symbols / `at` code-substrings) | **manual**, drift caught by `audit.js` |
| `sources[]` file lists, `sub` / `related` cross-refs | **manual**, drift caught by `audit.js` |

Nothing in `FLOWS[]` can be auto-generated — the flows are curated narratives traced from the real `.cpp`. The tool
does not *write* data; it tells you which anchors/refs broke so you can fix them by hand.

## The anchor model (what actually breaks)

Every codeable node resolves to source one of three ways (see `showCode` in the HTML):

- **`fn:'Symbol'`** — a function/variable name (optionally `Class::method`). The resolver scans the flow's `sources`
  for it. Use for anything with a clean, reasonably-unique symbol. A `Class::method` whose def isn't in the flow's
  sources triggers a repo-wide **tree fetch** at `REF` (audit lists these as *needs-live* — they can't be verified
  offline but resolve in the running explorer). **The viewer opens the best-ranked hit: a definition first, else a
  use in a check context (`if` / `==` / `&&` / `!`), else a call, else any reference** (`cvBestMark`). So an `fn`
  can *resolve* (audit OK) yet open the wrong line — e.g. `fn:'m_enableShadows'` (a member) opened its first
  check-context use (an unrelated `&& m_enableShadows` in `Update`), and `fn:'RenderShadows'` opens the flow's own `EveSpaceScene::RenderShadows`
  definition rather than the `m_rtManager->RenderShadows(…)` call the node means. Data members, template helpers
  and pure-virtual methods have no definition in the `.cpp`, so they hit this most often — anchor those with `at`.
  **`Class::name` anchors.** The marks are computed from the bare name, so before 2026-10-28 `fn:'EveImpactOverlay::CreateImpact'`
  opened `EveSpaceObject2::CreateImpact` whenever EveSpaceObject2.cpp was listed first. `showCode` now prefers a definition
  line containing `Class::name`, else the class-qualified line `cvPickBest` found, and only then the ranked best mark.
  It can still open another class's definition when the named class has no definition in the flow's sources (e.g. a
  participant label `Tr2RenderContext` for a method defined on `Tr2RenderContextBase`); `audit.js` reports those under
  WRONG-CLASS ANCHORS — anchor them with `at` on the intended line.
- **`at:'literal code substring'`** — an exact code fragment the resolver finds on a `cvStrip`'d line (comments/string
  literals blanked, so the needle must be real code and must not contain a string literal). It opens the **first**
  matching line, scanning `sources` in the listed order, and always wins over `fn`. Use it when `fn` is ambiguous:
  overloaded names (e.g. two `RenderFog`), members, backend files with few clean symbols, or a specific *line inside*
  a larger function (an inline sub-step). Make it unique (`git grep -n -F '<needle>' -- <sources>`), or at least make
  sure the first hit in source order is the intended one. Robust to line-number shifts; breaks only if that code text
  changes.
- **neither** — the node just opens the flow's first file at the top. Fine for structural decisions (`"already
  loaded?"`) and prose steps; `audit.js` lists these as *unanchored (informational)*, not errors.

Sequence **messages** with no `at` resolve from `<targetParticipant.label>::<message.label>` — so their code-mark
follows the message text; rename the method and you rename the label. Participants (class boxes) carry a `desc` and are
searchable/selectable but are **not** code-anchored.

## Routine update after code changes

> **Audit the same source you pin.** `audit.js` scans your **local working tree** (`git ls-files` + files on disk),
> not the `REF` tag. Before auditing, make the tree match the tag: `git checkout <tag>` and run, or confirm
> `git diff <tag> HEAD -- trinity/ trinityal/` is empty. Also **push the tag** — the viewer fetches raw files at `REF`,
> so an unpushed ref 404s.

1. **Bump the version** — set `REPO`/`REF` (search `const REF`) and the header badge to the new tag.
2. **Run the audit** — `node docs/architecture/tools/controlflow/audit.js` (read-only, exits non-zero on real problems).
   Act on the three actionable sections:
   - **BROKEN ANCHORS** — a declared `fn`/`at` no longer resolves. The function was renamed/removed, or the `at` text
     changed. Fix the anchor (or re-point the node). This is the main drift signal.
   - **DANGLING CROSS-REFS** — a `sub` / `related` / edge points at a missing flow or node id. Fix or remove it.
   - **MISSING / UNTRACKED SOURCE FILES** — a flow lists a `sources` path that's gone (renamed/moved) or not
     git-tracked. Update the path.
   The *needs-live* and *unanchored* sections are informational — scan them to confirm nothing that *should* be
   anchored slipped into them.
   **A clean audit only proves the anchors resolve.** It does not check that a node opens the *intended* line (see the
   ranking rule above), that steps are still in code order, or that `purpose` / `detail` / `note` / participant
   `desc` text is still true. After a release with real engine changes, also diff each flow's sources between the old
   and new tag (`git diff <old> <new> -- <sources>`) and re-read the narrated functions for every flow whose sources
   changed — the v4.0.2→v8.0.0 update found most of its errors this way (e.g. the GPU-picking rewrite, the removed
   resource sets, the moved light-manager creation), none of which the audit reported.
3. **Verify in the browser** — layout is auto-computed at render time, so the tool does not check it. Open the HTML,
   open the changed flow(s), confirm no node overlaps, double-click a couple of changed nodes (right file + line),
   and check any `↗` drill chips. (Preview locally with any static server, e.g. `python -m http.server`, then open
   the file; the code viewer needs the tag pushed to GitHub.)

## Handling specific changes

- **Function renamed** → update the node's `fn` (audit BROKEN points at it). If it was only reachable via an `at`
  fragment that included the name, update the `at` text too.
- **Code moved within a file / line shifted** → `fn` anchors are unaffected; `at` anchors are fine as long as the
  matched *text* is unchanged. Only a changed code line breaks an `at`.
- **Source file renamed/moved/removed** → update that flow's `sources[].path` (audit MISSING). If the anchored symbol
  moved to a different file, add/point `sources` at the new file.
- **Overloaded / duplicated symbol** (a new same-named function appears) → an `fn` may now open the wrong def; switch
  that node to an `at` fragment unique to the intended line.
- **Flow removed** → delete the flow object and scrub every `sub`/`related` that referenced its id (audit DANGLING
  lists them).

## Adding a new flow

Same recipe used for the existing 91 (keeps everything source-true):

1. **Trace it from real source** — read the actual method(s); build `nodes` + `edges` from the true control flow. Do
   not invent steps.
2. **Anchor every codeable node** — prefer `fn`; use `at` for overloads / backend files / inline sub-steps. Verify each
   substring/symbol against source *before* committing (a quick `git grep -n` per anchor).
3. **Wire it in** — set `phase` (startup/update/render/gpu/ondemand) + `subs` (keys in `SUBS`), `sources[]`, and
   `related[]`; add a `sub:'new-flow-id'` on the node/message in a parent flow that drills into it, and add the new id
   to that parent's `related`. Data-shape notes:
   - Activity node kinds are `start`, `action`, `decision` and `end` (there is no `fork`; use a decision for a choice
     between independent entry calls). A flow may have more than one `start`.
   - Edges are `{from, to, label?}` objects.
   - Sequence `frames` use **0-based step indexes** (`from:0` is step `n:1`); renumbering steps means shifting frames.
   - `sources[]` may list any git-tracked file, including shader `.fx` sources under `shaders/` (several flows do) and
     the offline compiler under `shadercompiler/` (effect-compile; its `subs` key is `shadercompiler`).
   - A `sub` on a `start` or `end` node is never opened; put the drill-down on an action / decision node.
   - Anchor a step at the line it narrates, not just its function: when the same line text occurs earlier in the
     sources (e.g. `cmf::ComputeWorldTransforms` is also called inside `UpdateAimingBone`), pick a neighbouring line
     that is unique, and say in the detail which call the step is about.
4. **Audit + browser-verify** — `audit.js` must show the new nodes resolving (no BROKEN) and all refs valid; then open
   it in the browser for 0-overlap layout, code-marking, and drills.
5. **Have the content re-verified** — a second reader who traces each node against the code catches what the audit
   cannot: call-order mistakes (e.g. GatherBatches runs before the light gathering in `EveSpaceScene::BeginRender`),
   missing failure / early-out edges, and anchors whose first match is an unrelated earlier line. In the v8.0.0 pass
   every new and existing flow had at least one such finding. Recurring ones from the second pass:
   - a step that runs *inside* another step's loop drawn as a straight chain (give it a back edge to the loop);
   - a decision with one exit, or two edges between the same pair of nodes (yes / no to one target): split the
     branch through an intermediate node instead;
   - "default value" claims about a member that another path overwrites every frame (e.g. volumetric
     `scaleFactor` / `castShadows`, set by `SetQuality` from the render driver's `PropagateSettings`): grep every
     writer of the member, not just its initialiser;
   - entry points claimed to be Python-reachable that are only C++ virtuals (check the `_Blue.cpp` exposure);
   - a function described as running "per frame" that also has extra callers (picking, background / UI object
     paths) re-running it with another frustum.
6. **Check the structure** — every node reachable from a `start`, no dead-end actions, every decision with at least
   two labelled exits, no duplicate edges, sequence `frames` inside the step range. The audit does not check this.
7. **Keep the diagram text short (readability pass, 2026-11-05)** — the diagram shows `label` / `note` / edge labels; the
   full story belongs in `detail` (hover tooltip + side panel). Limits: activity node labels ≤ 60 chars (start / end ≤ 40),
   sequence step labels ≤ 40 and notes ≤ 80, edge labels ≤ 32, titles ≤ 34. A label is a step name (what happens + the
   key function), not a sentence. The renderer cuts anything longer with "…" and shows the full text in the tooltip, but
   do not rely on that. Pick the kind by shape: a mostly linear hand-off between 2-5 objects with no loops is a
   **sequence** flow; anything with branches, early-outs or loops is an **activity** flow. A flow whose start fans into
   more than ~5 independent lanes should be an overview (one `sub` node per lane) plus one small flow per lane
   (see gpu-resource-pool / scene-object-kinds / tactical-ui / texture-atlas / screenshot-readback).
   Each lane flow carries `parent:'<overview id>'` (drawn as a crumb in the header, so the overview is one click away)
   and its "entered from overview" start node(s) carry `sub:'<overview id>'` (the drill chip leads back); the audit
   checks that the parent really drills into the lane.
   The overview groups each phase lane into topic groups: `GROUPS` (next to `PHASES` in the html) lists the group names per
   phase in display order, and every top-level flow names one of its phase's groups in `group` (a lane flow has `parent`
   instead and nests under its overview card behind the "n lanes" expander). The audit flags a missing or unknown group.
   Validators used by that pass live in `%TEMP%claude10alidate-*.js` (label limits, anchors preserved on a split / conversion).

## How the activity renderer lays a flow out (2026-11-05)

Ranks = longest path from the start node(s) over forward edges; nodes in a rank are ordered by barycenter sweeps and
placed side by side (widths capped, labels wrapped to ≤ 3 lines, the `fn` symbol as a line inside the box). A forward
edge that skips ranks gets an invisible pass-through node per skipped rank, so it is laid out between the real nodes.
Loops (edges back up the page) are drawn as small dashed `↩ target` reference nodes under their source (hover highlights
the target, click selects it); the **loop refs** checkbox in the header switches to shared side lanes instead, and the
choice is kept in `localStorage`. An end node that ≥ 3 edges converge on is cloned next to each source. Edge labels sit
on their own edge and are moved clear of nodes and other labels. Hover and click resolve to the drawn path nearest the
pointer (straight edges, loop stubs and shared lanes alike; a click re-resolves at the click position), show a tooltip and
open the side panel; a hovered or selected edge is never dimmed. Nothing in the data needs to know any of this.

## Frame timeline (`#frame`, added 2026-11-05)

The **Frame timeline** button in the header draws one BlueOS pump across the engine's threads from the `FRAME` literal next
to `GROUPS`: `lanes` (threads; `rows` per lane), `stages` (`lane`, `row`, ordinal `x0`/`x1` in 0–100 — order and nesting,
not time; `flow` + optional `flows` to open; `detail` for the tooltip / panel; `dashed` for work that is not frame-bound)
and `links` (where control or data crosses a lane; labels show on hover). The main lane has three rows: the tick, the
render-graph level inside it, the scene render driver's passes inside that. Facts come from TriDevice.cpp / TriDevice12.cpp,
EveSpaceScene.cpp (task group + Tr2ParallelDo), ContinueOnMainThread.cpp, Tr2PrimaryRenderContextDx12 (3 back buffers,
watchdog), Tr2TextureAnimation.cpp, and Blue's BlueOS::PumpOS / BlueResMan / CallbackMan (vendor sources under
`vendor/github.com/microsoft/vcpkg/buildtrees/carbon-blue/src/<hash>.clean/src/`). The audit checks every stage's lane
and flow ids and every link's endpoints. When a frame-level fact changes (new thread, new pass, different present /
fence scheme), edit the stage's `detail` and re-run the audit.

## Tools

`audit.js` is also a module: `tools/deps/scan-deps.js` requires it for `resolve()` / `FLOWS` to compute the dependency
matrix's flow hand-off measure; the report runs only when the script is executed directly.

| Script | Purpose |
| --- | --- |
| `audit.js` | Re-run the explorer's own `cv*` resolver over the local tree and report broken anchors, `Class::name` anchors that open another class's definition (WRONG-CLASS), dangling `sub`/`related`/edges, and missing/untracked `sources`. Read-only; exits non-zero on real problems. `CF_EXPLORER_HTML=<path>` overrides the target HTML. |

Transient outputs (if any tool ever writes them) use a leading `_` and are git-ignored by
`docs/architecture/tools/.gitignore`. The audit extracts the resolver *from the HTML*, so it can never drift from the
live code-viewer behaviour.
