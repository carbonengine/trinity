# Tr2Painter handover (2026-11-18, updated 2026-11-23)

Read this first in a new session. **2026-11-20:** segments paint a capsule (no aim, no depth window) and brushes
live in the pool, not the painter; see [Changes on 2026-11-20](#changes-on-2026-11-20). Later that day: paint
is kept only in bricks the surface passes through, and painters can keep coarse stain to fall back to after
eviction; see [Surface bricks and coarse stain](#surface-bricks-and-coarse-stain-2026-11-20-later). **2026-11-23:**
surface bricks buried inside the mesh are dropped too; see [Shell](#shell-buried-bricks-2026-11-23). The list is
built on the background worker and paint waits for it; see
[Background surface build](#background-surface-build-2026-11-23). It covers where the code is, how it works now, what was measured,
and what is open. The design docs are in `D:\perforce\eve-frontier\.scratch\tr2painter\`
(`overview.md`, `CONTEXT.md`, `contracts/`, `adr/0001-0007`). Parts of them are stale; see
[Stale docs](#stale-docs).

## The user's working rules

These are also in the auto-loaded memory (`~/.claude/projects/C--Users-olafurth-github-com-trinity/memory/`).

- **Change files only when asked in so many words** ("do it", "implement", "fix X"). A goal, a status
  report or an open-items list is not a request. Explain how things work, propose, then wait.
- **Never stage, commit or push**, and don't offer to. The user commits.
- **Debugging:** give a theory as "Theory (unverified): …" and ask before spending time validating it.
  Don't attach a fix to an unchecked theory.
- **Python only feeds data.** Meshing, uploads, packing and binding live in trinity.
- **Perf probes:** do nothing per frame for measuring. Snapshot totals at phase boundaries and format the
  report once, at the end.
- **Perforce:** never `p4 add` the throwaway Frontier files. The org forbids `p4 grep`/`files`/`fstat`/
  `sizes`/`annotate` on wildcard depot paths. Search the local workspace instead.
- **The user runs the probe and Graphite themselves.** You build, test on stub, and tell them what to run.

## What Tr2Painter is

Generic object-space paint for one target, stored in sparse 8³-texel bricks (neighbours share faces, so
a brick spans 7 texel intervals). There are two layers:

- **Alive:** glows and expires. Per texel it holds a death time and a brush id, combined with `max`.
- **Stain:** RGBA8 that stays until cleared or evicted. What the channels mean is up to the consumer's shader:
  a colour, a coverage, or (for the asteroid) a scar's proximity in red.

The first consumer is composite (voxel) asteroid laser scars in EVE Frontier. This replaces the
32-stroke ScarStrokeMap loop and cell-sized soot.

Cut from v1 by agreement: PaintRay, EndStroke, geometry input, strokeJoin*, threading, and migrating the
asteroid consumer.

## Changes on 2026-11-20

The user raised three things: (1) stair-stepped paint where a hit is oblique, (2) the painter shouldn't
store brushes, (3) no LOD or culling of paint data. All three are done; (3) was done afterwards, see the last
bullet.

- **(1) Oblique hits.** Cause, confirmed by the user: the depth window's planes were at right angles to the
  aim, faded over one texel, and cut across the surface inside the brush radius once the hit was oblique
  (past ~27° for the Object Painter's brush, ~10° for the class defaults). The user chose to drop the
  direction altogether rather than pass a surface normal: `PaintSegment` lost `aim`, the brush lost
  `depthFront`/`depthBack`, and a segment paints a capsule (see Python API). Accepted trade-off: walls
  thinner than the radius show paint on both sides.
- **(2) Brushes in the pool.** See "Brush table" under Python API and the brush curve region under
  `PainterData` layout. The user's choices: the pool keeps a reference to a brush while its paint glows;
  with all 256 entries glowing, new brushes paint stain only.
- **Built and checked:** 43/43 painter tests on stub; TrinityDev dx11, dx12 and stub built; INSTALL run;
  `Painter.fxh` copied to Frontier and 18 binaries rebuilt (`voxelsurfacemeshpainter`, `paint`,
  `paintvoxel`, dx11 + dx12). Frontier callers updated: the probe (`painteractions.py`), the asteroid
  comparison (`_painted.py`) and the Object Painter (`_painting.py`, `_window.py`). **Not run in Graphite
  or the probe yet**, and the Graphite pyds are the user's to swap.
- **(3) LOD and culling** (the user approved c1 + l1; done later the same day): painters whose owners don't
  show the paint queue segments and paint them once shown (c1), and space objects fade the paint by their
  size on screen and stop sampling it once faded out (l1). See [Binding](#binding) and
  [Visibility and deferred painting](#visibility-and-deferred-painting-2026-11-20). 54/54 painter tests on
  stub; dx11/dx12/stub built; INSTALL run; `Painter.fxh` and `PerObjectData.fxh` copied to Frontier, the
  three consumers pass the fade, and their 18 binaries were rebuilt. Not run in Graphite or the probe.

## Surface bricks and coarse stain (2026-11-20, later)

The user saw blocky holes once stain got "cleared": most likely eviction (the pool full, the least recently
painted 0.7 m bricks dropped whole; unverified, the Object Painter's stats line shows "N evicted"). Measured
on a flat surface with a 1 m stain at 0.1 m texels: a 10 m stroke stored 247 bricks, only 54% of them
crossed by the surface (19% of the texels next to it), because the capsule paints air and rock too. The user
chose (1) store only surface bricks and (2) a coarse fallback as an option ("in the asteroids we can store
soot in a voxel channel").

- **(1) Surface bricks.** Shaders sample only on the surface, and only the brick a sample lies in (shared
  faces), so a brick the surface doesn't pass through is never read. `Tr2Painter::SetSurface( geometry,
  meshIndex )` gives the painter a `Tr2GeometryProvider`; `EveSpaceObject2::UpdateSyncronous` sets its mesh
  every frame (cheap when unchanged). At the first paint once the geometry `IsGood`, `RefreshSurface` (since
  2026-11-23 `StartSurfaceBuild`, with the marking on the background worker; see
  [Background surface build](#background-surface-build-2026-11-23)) reads
  the most detailed loaded LOD with `ProcessMeshTriangles` (main thread; maps the CPU-readable buffers both
  mesh and voxel geometry have) and marks every brick a triangle meets (separating-axis test against the
  closed brick, so a triangle on a face marks both bricks), plus `surfaceMargin` metres (default 0). The
  list is a bit per brick by top-level entry. Bricks off the list get no paint, and existing ones off it are
  freed when the list is (re)built.
- **How changes are noticed:** the painter is an `IBlueAsyncResNotifyTarget` of the geometry, as
  `EveSpaceObject2` already is. `RebuildCachedData` (mesh reload, voxel geometry rebuild after its data
  changes) marks the list stale; the next paint rebuilds it. Until a list exists (geometry loading, or no
  triangles readable) paint goes everywhere, as before. Mined faces start clean (soot never went inside the
  rock). Animated meshes don't matter: paint lives in the undeformed position (`inVtx.pos`), which is what
  the list is built from.
- `SetSurfaceTriangles( corners )` sets the surface as triangles instead (owners without a mesh, tests; the
  stub runner has no device, so voxel geometry builds no meshes there). `SetSurface( None, 0 )` or an empty
  list means no surface.
- **(2) Coarse stain** (`painter.coarseStain`, off by default; pool `SetCapacities(..., coarseBlocks)`,
  default 0, max 4095). A painter with it keeps, per page, a coarse block of the stain at the page's 9³ brick
  corners: the corner texels themselves (exact, and the same in every brick sharing them). Its index + 1 is
  in bits 20-31 of the top-level entry (page + 1 in bits 0-19), so the shader needs no extra lookup. The block
  holds a page reference, so it outlives the page's bricks. Where a brick has no stain slot, the shader (and
  `Sample`) blends its 8 corners. A brick whose stain was evicted is remembered per block; painting it
  again starts from the blended corners. `ClearRegion` clears corners in the box and frees blocks that end
  up empty; turning `coarseStain` off frees them all.
  - Trade-off (my choice, not the user's): corners are point samples. Averages or maxima would spread a
    neighbour's stain up to a brick into evicted bricks; point samples stay consistent and clear exactly,
    but a stain smaller than a brick that misses every corner still vanishes on eviction. The Object
    Painter's 1 m brush on 0.7 m bricks always covers corners.
- **Built and checked:** 71/71 painter tests on stub (9 surface, 8 coarse); TrinityDev stub, dx11 and dx12
  built; `Painter.fxh` copied to Frontier and the 18 binaries rebuilt; INSTALL run. **Not run in Graphite or
  the probe.** The geometry path (`ProcessMeshTriangles`, the notify target, `EveSpaceObject2` handing its
  mesh over) is only compiled: the stub runner can't build meshes.
- **To check in Graphite:** the Object Painter's "N evicted" after a few Scatters; `painter.surfaceBrickCount`
  > 0 once painted; fewer stain bricks per Scatter than before; paint still on the surface at every LOD
  distance (raise `surfaceMargin` if a lower LOD's surface loses paint). Coarse stain needs
  `coarseStain = True` and coarse blocks in the Object Painter's `POOL_CAPACITIES`, which it doesn't set
  (offered the user a checkbox for it; no answer yet).
- Unknowns: the cost of reading a big mesh back on dx11/dx12 (one-off per geometry change, unmeasured);
  whether streaming in a better LOD later notifies the painter (if not, the list stays from the LOD that was
  loaded first).

## Shell: buried bricks (2026-11-23)

The user pointed out that meshes can have geometry inside them that can't be painted, and asked whether the
shell could be found. I offered four ways: flood-fill the outside, winding numbers, visibility rays, or
artist-marked areas. The user picked the flood fill ("lets go with 1").

- **What it does** (`Tr2Painter::DropBuriedBricks`, called by `BuildSurfaceList` after marking): starting from
  beyond the painter's box, it floods every brick that isn't a **wall** (a brick a triangle itself passes
  through, margin aside). It works a page at a time with bit shifts: a `PageBits` word is a z layer, bit `x + 8y`.
  Pages without walls are reached as a whole. Then it keeps the surface bricks within
  `SHELL_REACH` (2) + ceil(margin in bricks) of a reached brick or the box's outside (a box around each brick:
  padded rows of a 64-bit word, widened along x, y, then z), and takes the rest off the list as buried. The
  usual free loop then frees their paint.
- **Why 2 bricks:** SAT marks every brick a triangle touches, with a 1e-3 brick pad. So a plane that runs
  within the pad of a brick face marks the brick above as a wall too, and the brick a visible point lies in can be
  two from open bricks. One brick would drop it.
- **Walls without the margin:** with `surfaceMargin` > 0, `MarkSurfaceTriangle` also marks the triangles'
  own bricks into a separate map, so a margin can't seal a hole. With margin 0 the list itself is the walls.
- **Behaviour:** closed hulls bury what's inside, more than 2 bricks (+ margin) in. Holes wider than a brick
  let the outside in, which is right when you can see in through them. Cracks narrower than a brick stay
  sealed. Out-of-box space counts as outside. **Weak spot (known, the user was told):** a visible crevice
  narrower than a brick and deeper than ~2 bricks loses paint deep inside. Not done: finer flood inside surface
  bricks, or a separate depth knob (`surfaceMargin` already widens the reach).
- **API:** `painter.shellOnly` (bool, default **True**, rebuilds the list at the next paint) and read-only
  `painter.buriedBrickCount`. `surfaceBrickCount` counts only kept bricks. The Painter Surface debug label
  reads "N bricks, M buried". The on/off switch and the count were my additions, for A/B and checking.
- **Cost** (stub, `RefreshSurface` = first paint after `SetSurfaceTriangles`, two concentric icospheres of
  20480 triangles each, min of 3; script in the session scratchpad, not kept):

  | | pages | surface / buried bricks | Internal off → on | TrinityDev off → on |
  |---|---|---|---|---|
  | asteroid (0.33 m texel, r 280 + 150 m) | 35,937 | 277,505 / 79,695 | 128 → 134 ms | 1.15-1.20 → 1.24-1.25 s |
  | Object Painter limit (0.1 m texel, r 130 + 60 m) | 125,000 | 651,680 / 138,560 | 280 → 307 ms | 2.5 → 2.7-3.0 s |

  The shell adds ~5-10%. The list build itself was the real cost (128 ms on the main thread at every rebuild);
  the background build below fixed that.
- **Tests:** `TestPainterShell`, 8 tests (closed hull with an inner cube, wide hole, narrow crack, the margin
  doesn't seal holes, the margin keeps deeper bricks, on/off). 80/80 painter tests pass on stub (TrinityDev).
  Built TrinityDev and Internal stub only: **dx11/dx12 not built, INSTALL not run, not seen in Graphite.**
  `Painter.fxh` didn't change, so no shader rebuild is needed.

## Background surface build (2026-11-23)

The user asked whether the list build could run on a thread, with paint ready once it's done. I measured
first: a standalone copy of the marking loop (scratchpad, not kept) showed ~90% of the time was the
triangle/brick SAT test, which recomputed all 13 axes per brick, and its 3 box axes can never reject a brick
inside the triangle's padded box. The user approved four things ("yes"): (1) a faster test, (2) queue paint
before the first list too, (3) `Sample`/`ClearRegion` wait for a running build, (4) a synchronous switch for tests.

- **Faster marking** (`MarkSurfaceTriangle`, now static on a `SurfaceBuild`): the SAT is set up once per
  triangle. That's the normal first, then the 9 edge axes, each with the triangle's extent widened by the
  brick's radius for the margin and for walls. The box axes are skipped for the surface test; for walls they
  are an index range. `TriangleMeetsCube` is gone. The results are the same bricks, none missing, plus a few extra
  from float rounding at the 1e-3 pad: 4 of 357,204 and 30 of 790,270 in the benchmark. Single-threaded, no
  parallel marking (it was 13 ms with 8 threads in the benchmark; not done, as the worker is single-threaded
  and shared with geometry builds).
- **The build** (`StartSurfaceBuild`, main thread): once the list is stale and the geometry is loaded, it copies
  the triangles (`ProcessMeshTriangles` stays here, it maps buffers; or `m_surfaceTriangles`), layout, margin
  and `shellOnly` into a `std::shared_ptr<SurfaceBuild>`, and hands a heap copy of the pointer to
  `Tr2BackgroundWorker` (`RunSurfaceBuild`; the same single-thread worker procedural geometry uses). The
  worker runs `BuildSurfaceList` (marking + `DropBuriedBricks`, both static on the build) and calls `Finish`.
  Whoever `Claim`s the build first runs it: a waiting main thread runs it itself if the worker hasn't started,
  so it doesn't queue behind geometry builds.
- **Taking it** (`ApplySurfaceBuild`, main thread): the pool's Update → `ApplyVisibility` takes a finished
  build (moves the list in and frees bricks off it), then paints the queue if visible. `ApplyVisibility` also
  starts a stale build that queued segments wait for (e.g. once the geometry has loaded).
- **Paint while pending** (`IsSurfacePending` = a build exists, or stale with readable triangles):
  `PaintSegment` queues into the visibility queue (same 1024 cap; past it the oldest paints at once by the
  current list). This applies before the first list too. A geometry with no readable triangles sets
  `m_surfaceUnreadable`: paint goes by the list there is (or anywhere), and each paint retries, as before.
  `Sample` and `ClearRegion` call `UpdateSurfaceBuild( true )`, which waits for or runs the build, then paint
  the queue.
- **Cancelling:** `SetSurface`/`SetSurfaceTriangles`/layout changes (`ForgetSurface`), geometry rebuilds
  (`RebuildCachedData`) and `surfaceMargin`/`shellOnly` changes (`MarkSurfaceStale`) set the build's
  `cancelled` flag and drop it; the worker checks every 4096 triangles and pages, and frees the build when
  done. The destructor cancels too.
- **API:** `painter.synchronousSurface` (default False; not persisted) builds on the calling thread at once,
  as before. The tests' `make_painter` sets it. Read-only `painter.surfacePending`. The debug label shows
  "building" / ", rebuilding".
- **Measured** (Internal stub, the shell benchmark's spheres, `shellOnly` on): main-thread `PaintSegment` that
  starts the build **0.2 ms**. The list is ready **40 ms** later for the asteroid (before: 134 ms synchronous)
  and **80 ms** later at the Object Painter's limit (before: 307 ms). Synchronous builds are 39 / 80 ms.
- **Still on the main thread:** reading a real mesh. On dx11 `MapForReading` copies to a staging buffer and
  maps it, waiting for the GPU. Unmeasured (stub has no device). For voxel asteroids the triangles exist on
  the CPU during the procedural build, which could hand them over instead (not done).
- **Tests:** `TestPainterSurfaceBuild`, 7 tests (paint waits, `Sample` and `ClearRegion` wait, a new surface
  while building, a settings change while building, destroying the painter while building). 87/87 pass on
  stub, and the threaded classes passed 20 repeats. Not built for dx11/dx12, not run in Graphite.

## Voxelised look (investigated 2026-11-23; nothing changed in trinity's painting)
- **Symptom (Graphite, dx12, Object Painter on Testerspheres):** densely painted spheres show rings around the
  poles and a lattice down the sides. The user's `Paint.fx` shows it in `lit` and emission, not in raw stain or glow.
- **Ruled out, with evidence:** the GPU copy (`DebugGetData` read-back: all texels equal the painter's own);
  the paint data (dumps: neighbouring bricks agree on every shared texel, no peaks on brick faces); shader
  binaries (current, built against the only `Painter.fxh`); pixels landing in unpainted bricks (a debug view
  of the lookup: painted spheres read painted bricks everywhere); sun shadows.
- **Cause (reproduced on stub, no GPU):** the brush's linear falloff makes a sharp peak along each stroke,
  and the max-combine leaves sharp valleys where strokes meet. Trilinear filtering can't hold either at 0.1 m
  texels, so it puts their corners on texel planes (every 0.1 m; not brick faces). Paint.fx multiplies by
  `1 - stain.a`, and where coverage is near 1 that turns small errors into large ones. A Python copy of the
  painter (matches stub `Sample` exactly) measured, on a densely painted 1.7 m sphere: |sampled − exact|
  coverage mean 0.017, 99th percentile 0.048; where coverage > 0.8 the error is 1.5× `1 - coverage` at the 90th
  percentile.
- **Options measured:** a smoothstep falloff (`1 - (3x² - 2x³)`) cuts the error about 3× (mean 0.006) but
  leaves the valleys, so some pattern stays. Remapping coverage in the shader so ≥ 0.8 shows as solid
  (`stain *= min(1 / 0.8, 1 / max(stain.a, 1e-4))`, premultiplied-safe) removes it in display terms, with soft
  edges kept. The glow at radius 0.1 m (one texel) is too thin for the grid; it needs about 3 texels.
- **Scripts** (session scratchpad, not in the repo): `voxrepro.py` (stub paint + sample),
  `voxrender.py`, `voxvariants.py`, `voxdisplay.py`, `gpucheck.py`, `gpudump.py`, `analyse.py`.

## Code state

trinity repo, branch `cave-painting`. The painter was committed as `4d47ef08` ("Tr2Painter"). The surface
bricks and coarse stain are uncommitted: `Tr2Painter{.h,.cpp,_Blue.cpp}`, `Tr2PainterPool{.h,.cpp,_Blue.cpp}`,
`EveSpaceObject2.cpp`, `Painter.fxh` and `test_painter.py`. The list below is from before the commit.

**Naming:** the layer that stays was called "scar" until 2026-11-18. It's now "stain" everywhere in the
painter: the API, the stats, `Painter.fxh`, the internals and the tests. Consumer code that means the
asteroid's laser scars keeps "scar": `PaintedScar`, `PAINT_SCAR_RADIUS_M`, `SCAR_RADIUS_M`, the probe's
`paint_hidden_scar` and its phase names.

New, untracked:
- `trinity/Tr2Painter{.h,.cpp,_Blue.cpp}`
- `trinity/Tr2PainterBrush{.h,.cpp,_Blue.cpp}`
- `trinity/Tr2PainterPool{.h,.cpp,_Blue.cpp}`
- `shaders/include/Carbon/SpaceScene/Painter.fxh`
- `trinity/tests/Python/tests/test_painter.py`
- `doc/tr2painter-handoff.md` (this file) and `doc/tr2painter-paintbench.py`

Modified, tracked:
- `trinity/CMakeLists.txt` and `shaders/CMakeLists.txt` (painter sources and include)
- `shaders/include/Carbon/SpaceScene/PerObjectData.fxh` (`PainterIndex`)
- The painter owners: `trinity/Eve/SpaceObject/EveSpaceObject2{.h,.cpp,_Blue.cpp}` and
  `trinity/Eve/EveEffectRoot2{.h,.cpp,_Blue.cpp}`
- The per-frame driver: `trinity/Eve/EveSpaceScene.cpp`
- Batched buffer updates in the AL:
  - `trinityal/include/Tr2BufferAL.h` and `trinityal/src/Tr2BufferAL.cpp`
  - `trinityal/dx11/Tr2BufferALDx11.*`
  - `trinityal/dx12/Tr2BufferALDx12.*` and `trinityal/dx12/Tr2ResourceHelper.*`
  - `trinityal/metal/Tr2BufferALMetal.*`
  - `trinityal/stub/Tr2BufferALStub.*`
  - `trinityal/tests/Buffer.cpp`

## How it works now

### Python API
- `trinity.GetPainterPool()` returns the process-wide `Tr2PainterPool`. It has `Update(now)`,
  `SetCapacities(stainBricks, aliveBricks, pages, tableWords, coarseBlocks=0)` (defaults 8192 / 1024 / 1024 /
  2^20 / 0; raises while any painter holds paint, coarse blocks included; the buffer is capped at 2^27
  words), `GetStats()`, `ResetPeaks()`, `time` and `buffer`. `DebugGetData()` (2026-11-23, for the
  brick-edge investigation) sends queued uploads, reads the whole buffer back from the GPU and returns its
  words as bytes; it stalls, and raises RuntimeError while the buffer doesn't exist (always on stub, which has
  no device). The buffer is now created with `Tr2CpuUsage::READ` too, which only allows the read.
- `Tr2Painter` attributes: `boundsMin`/`boundsMax`, `metresPerUnit` and `texelSize` (changing any of them
  clears the paint), `surfaceMargin` (metres), `shellOnly` (default True), `synchronousSurface` (default False)
  and `coarseStain`. Painters hold no brushes.
- `Tr2Painter` methods: `PaintSegment(p0, p1, brush, age=0)` (the `Tr2PainterBrush` itself),
  `ClearRegion(min, max)`, `Clear()`, `Sample(pos)`, which returns `(alive, stain)` on the CPU,
  `SetSurface(geometry, meshIndex)` and `SetSurfaceTriangles(corners)`.
- `Tr2Painter` read-only properties: `bufferIndex`, `brickCount`, `stainBrickCount`, `aliveBrickCount`,
  `coarseBlockCount`, `surface`, `surfaceMeshIndex`, `surfaceBrickCount`, `buriedBrickCount`, `surfacePending`,
  `visible` and `deferredSegmentCount`; method `ReportVisibility(visible)`. While `visible` is False or
  `surfacePending` is True, `PaintSegment` queues segments (see "Visibility and deferred painting" and
  "Background surface build").
- `Tr2PainterBrush` controls the footprint (`stainRadius`, `aliveRadius`), the stain (`stainValue`,
  `stainAddMask`) and the glow (`aliveTime`, `aliveFalloff`, `aliveColor` as a Tr2CurveColor,
  `aliveIntensity`).
- **Footprint:** a segment paints every texel within a radius of it, falling off with the 3D distance to
  it: stain proximity `1 − d / stainRadius`, glow weight `(1 − d / aliveRadius)^aliveFalloff`. There is no
  direction: an oblique hit paints the surface the same as a head-on one. Walls thinner than the radius
  show paint on both sides (the user accepted that, 2026-11-20).
- **Brush table (in the pool):** 256 entries, shared by every painter. Paint that glows takes its brush's
  entry (found by brush pointer, or a free one); alive texels store the entry as their brush id. The pool
  holds a reference to the brush and keeps the entry until that paint's latest death has passed (plus two
  ticks), then frees it. Stain-only paint takes no entry. While all 256 hold glowing brushes, a new brush's
  segments paint only the stain (logged once until an entry frees). Both behaviours were the user's choice.
  `GetStats()` has `brushesUsed` / `brushesCapacity`.

### Clock
Paint is stamped with the pool's time (blue sim time in seconds) minus `age`. Paint that is already dead
at that age writes only the stain. Sim-clock rebases shift every stored time (`OnSimClockRebase` →
`ShiftClock`). The design contract in `.scratch` still says `birth`; the code takes `age`.

### Per-frame driver
`EveSpaceScene::UpdateFrame` calls
`Tr2PainterPool::GetIfCreated()->UpdateForFrame( recordingFrame, SimTimeToSeconds( simTime ) )`. That
runs once per frame across scenes, and only once a painter has created the pool.

### Binding
Owners have a `painter` attribute. They write two PS-only per-object fields, appended last to
`EveSpaceObjectPSData`: `painterIndex` (`painter->GetBufferIndex()`, or 0) and `painterFade` (float), plus
2 pad words. In HLSL they are `PerObjectPS.PainterIndex` (offset 464) and `PerObjectPS.PainterFade`
(offset 468); the C++ struct's size didn't change when the fade was added.

- **`EveSpaceObject2`** takes the buffer index in `UpdateAsyncronous` (`m_painterBufferIndex`). In
  `UpdateVisibility`, which runs once per view and in parallel across objects, `UpdatePainterVisibility`
  works out the fade with `Tr2Painter::GetScreenFade( diameter, low, medium detail threshold )`, from the
  mesh's estimated pixel diameter (the bounds-with-children one when the mesh wasn't sized). It writes the
  fade, writes the index or **0 where the fade is 0** (so far objects do no lookups), and reports to the
  painter (`ReportVisibility( fade > 0 )`). A view where the object isn't visible reports false and leaves
  the fields as the last visible view set them; `m_display` off reports false. The per-object constant
  buffer is filled once a frame at the first draw (`Tr2PersistentPerObjectData`), like the SH lighting the
  same function's neighbour writes, so the first view to draw the object decides the frame's fade.
- **`EveEffectRoot2`** fills them in `GetPerObjectStructs` with fade 1 and never reports: it doesn't track
  its visibility or screen size, so its paint always shows and its painter paints at once.

Shaders include `Carbon/SpaceScene/Painter.fxh` and call
`PainterSampleVolume( PerObjectPS.PainterIndex, undisplacedObjectPos, PerObjectPS.PainterFade )`, which
returns `PainterSample { alive, stain }` with both layers multiplied by the fade. The two-argument
`PainterSampleVolume( index, pos )` is unchanged (no fade). Index 0 means nothing to sample.

User decisions here: no VS field, no instancing support yet, and not on Tr2GeometryProvider.

### Visibility and deferred painting (2026-11-20)
Owners report whether they show the paint (`Tr2Painter::ReportVisibility`, atomic flags, any thread; also
exposed to Python). At the start of each pool `Update`, before any painter uploads, every painter takes the
reports made since the last Update (`ApplyVisibility`): **some reports and none visible → not visible;
otherwise (a visible report, or no reports at all) → visible**, so painters nobody reports on behave as
before. While not visible, `PaintSegment` queues `{p0, p1, brush reference, birth}` instead of painting.
When the painter is visible again, that Update paints the queue oldest first with the age the segments
have by then (expired glow writes only stain) and the brush's settings then. Reports are made during
rendering, so they take effect one frame later.

- **Cap:** `Tr2Painter::MAX_DEFERRED_SEGMENTS` = 1024 per painter; past it the oldest is painted at once.
- `Clear` (and so layout changes) drops the queue; `ClearRegion` and `Sample` paint it first;
  `ShiftClock` (sim-clock rebase) shifts queued births.
- Python: `painter.visible`, `painter.deferredSegmentCount`, `painter.ReportVisibility(visible)`,
  `trinity.GetPainterScreenFade(pixelDiameter, low, medium)`; `GetStats()` has `deferredSegments` (queued
  now) and `deferredSegmentsTotal`. Queued segments count in `segments*` when they're painted.
- "Visible" means the paint can be seen: an EveSpaceObject2 that is drawn but faded out (fade 0) reports
  false too, so painting waits until the object is close enough to show it.

### `PainterData` layout
`PainterData` is one pool-wide `StructuredBuffer<uint>`, auto-registered in `GlobalStore()`. The user
picked a StructuredBuffer over a ByteAddressBuffer for Metal safety. All sizes are in words; see
`Tr2PainterLayout` in `trinity/Tr2PainterPool.h`, which must match `Painter.fxh`.

- **Words 0-5:** where the page, stain, alive, table, brush curve and coarse regions start.
- **Pages:** 512 entries each. An entry holds stain slot + 1 in bits 0-15 and alive slot + 1 in bits 16-31.
- **Stain bricks:** 512 words, one RGBA8 per texel.
- **Alive bricks:** 512 words, one **state** word per texel: death ticks since the painter's epoch
  (bits 8-31, 240 ticks per second) and the brush (bits 0-7). 0 means nothing alive.
- **Table region:** one first-fit range per painter, starting at its `bufferIndex`:
  - A header of 8 words: origin (3 floats), 1/texel (float), top-level dimensions (3 uints), and
    **word 7 = the clock** (float ticks since the epoch).
  - The top-level table: one entry per 8³ bricks, page + 1 in bits 0-19 and coarse block + 1 in bits 20-31.
- **Brush curve region** (after the table region, fixed size): 256 entries × `BRUSH_CURVE_WORDS` = 513
  words (about 513 KB), one per brush table entry. Each is samples per tick (float, 0 = no glow) followed
  by 256 RGBA16F samples from birth to death. It counts toward `SetCapacities`' 2^27-word limit.
- **Coarse region** (last): `coarseBlocks` × 729 words, each the stain (RGBA8) at one page's 9³ brick
  corners, x fastest. None by default.

### Per-frame work (`Tr2Painter::UpdatePaint`)
1. **Retire** live bricks whose latest death (`pool.GetAliveSlotDeath`) has passed.
2. **Upload** dirty stain and alive bricks.
3. **Upload the table:** the whole table if `m_topDirty`, otherwise only the clock word while anything is
   alive.

Alive bricks are uploaded only when painting, `ClearRegion` or an epoch rebase changes them.

The pool itself, in `Update`: frees expired brush entries first (even with no painters, so it drops the
brush references), and after the painters re-samples the curve of every brush entry in use
(`RefreshBrushCurves`), uploading only the ones that changed or aren't on the GPU yet. Curves can change at
any time, so this runs every frame while an entry is in use; its time counts as "resolve".

### GPU decode
`_PainterDecodeAlive` in `Painter.fxh` reads, per corner, the state, the brush's samples per tick and the
**nearest** of 256 curve samples (curve at `PainterData[4] + brush × 513`), then blends the 8 corners
trilinearly. CPU `Sample()` evaluates the
curve exactly instead (documented).

The nearest-sample choice and per-corner decode were my implementation choices, not decided by the user.

This replaced the per-frame CPU resolve. It is ADR-0004's own fallback ("decode in the consumer"). The
user chose it knowing that each glowing pixel now does about 2-3 times the alive-layer loads.

### Uploads
`Tr2PainterPool::Upload` queues words and merges contiguous writes. `FlushUploads` sends the whole frame's
queue at the end of `Update` with one `Tr2BufferAL::UpdateBufferRegions` call. It also flushes early if
the queue grows past the buffer size.

On a flush failure the painters stop sampling (`OnBufferReleased`) and everything is uploaded again next
frame. Releasing the buffer drops the queue.

### New AL call
`Tr2BufferAL::UpdateBufferRegions( regions, count, data, dataSize, ctx )` takes
`Tr2BufferRegionAL{ dstOffset, srcOffset, size }`. The range checks are in `src/Tr2BufferAL.cpp`.

| Platform | What it does |
|---|---|
| dx12 | One scratch, one barrier pair, N `CopyBufferRegion` (`Tr2ResourceHelper::UpdateBufferRegions`) |
| dx11 | One `UpdateSubresource` per region, or one map for `WRITE_OFTEN` |
| Metal | One staging buffer and N copies. **Never compiled.** |
| stub | Validation only, like its `UpdateBuffer` |

### Stats
`GetStats()` keeps the old names, but "resolve" now means the alive upkeep (retiring and curves), and
`bricksResolved` counts live bricks checked. It reports:

- `*LastFrame` values
- `peak*` values (since `ResetPeaks`)
- `*Total` values and `framesTotal`, which only grow
- used and capacity counts, including `tableWords*` and `bufferBytes`
- `deferredSegments` (queued now) and `deferredSegmentsTotal`

The same figures are blue stats under `Trinity/Painter/*`.

## Measurements (2026-11-18)

**Important:** the probe loads the **TrinityDev** flavor. `cmake/CcpBuildConfigurations.cmake`
(`add_trinity_dev_debug_flags`) compiles trinity's own targets with `/Od /ZI`, while the dependencies get
`/O2`. So every CPU number from the probe is from unoptimised code. Driver costs, such as dx12's per-call
upload allocation, are real in any flavor.

**dx12 probe** (TrinityDev). The reports are `%TEMP%\painter_smiley_report.txt`, plus the user's copy
`painter_smiley_dx12_report.txt`.

| | 13:23, before batching | 14:10, batched uploads | 14:41, GPU decode |
|---|---|---|---|
| Traced smiley, ms a frame | 506 | 33.9 | **8.94** |
| Upload cost per brick | 366 µs | 1.8 µs | — |
| Resolve/upkeep per frame (traced) | 229 ms | 22.5 ms | **0.44 ms** |
| Bricks uploaded a frame (traced) | 1,014 | 1,009 | **76** |
| Scars only, ms a frame | 27.5 | 2.66 | 2.84 |
| GPU frame time while tracing | — | 9.9 ms | 3.5 ms (1.1 ms with no paint) |

For reference, dx11 at 13:25 (before batching, CPU resolve) traced at 25.7 ms a frame, at 1.2 µs per
upload.

**Paint benchmark** (stub, `doc/tr2painter-paintbench.py`, the probe's brush and painter on a flat
surface). Times are per segment.

| | TrinityDev `/Od` | Internal `/O2` |
|---|---|---|
| Traced segment (1.25 m) | 3.85 ms | **0.55 ms** |
| Instant segment (2 m) | 4.34 ms | **0.64 ms** |
| Measuring texels only (nothing written), traced | 3.23 ms | 0.48 ms |
| Pool update per frame while tracing | 0.50 ms | 0.10 ms |

- **In `/O2`, about 88% of paint is the texel-measuring loop.** One traced segment measures 35,264 texels
  in 108 bricks, at about 13 ns each.
- **Only 33% of those get stain, and 53% are inside the depth window.** The search box uses the 4.6 m reach
  on every axis, but the footprint is only 4.7 m deep along the aim.
- **The rest is small.** Writing stain costs about 0.07-0.11 ms; glow and `pow` are within the ±10% noise.

**After the capsule (2026-11-20, TrinityDev `/Od` stub, 1 repeat; Internal not run):** traced segment
**2.07 ms** (3.85 ms on 11-18; different sessions, so not a strict A/B), instant 2.30 ms, measuring only
1.59 ms. One traced segment now measures 25,120 texels in 86 bricks (reach 4.0 m instead of 4.6 m); 55% of
them are within reach and all of those get stain (13,743 texels, 74 bricks painted). More texels get
stain than before, because the capsule also paints the rock behind the surface up to the radius.

## Open items, in priority order

0. **LOD and culling of paint data.** The user approved c1 + l1 (2026-11-20); both are implemented (see
   [Visibility and deferred painting](#visibility-and-deferred-painting-2026-11-20) and [Binding](#binding)),
   tested on stub (the painter side and the fade formula; the owner side needs a rendered scene, so it is
   only compiled), and **not yet seen in Graphite or the probe**.
   - Not done: (l2) a coarse level (one value per brick) against mid-distance aliasing, only if l1 isn't
     enough. Painter upkeep (retire, clock upload) still runs every frame for hidden painters; it is cheap.
   - To check in Graphite: the paint fades out and back as the camera pulls away and returns; painting an
     object out of view, then turning to it, shows the paint a frame after it comes into view.
1. **Paint CPU cost.**
   - (a) **Tighter search box: done by the capsule** (2026-11-20). The box is the segment's bounds plus the
     radius, and texels beyond it are rejected on the squared distance before the sqrt.
   - (b) **Cheaper per-texel maths.** Incremental computation per row, floats relative to the segment,
     and an 8-texel brick row as one AVX vector.
   - (c) **Caller side:** fewer segments, for example painting every 50-100 ms instead of every frame.
   - (d) **Float instead of double** (the user asked whether doubles are needed, 2026-11-20; proposed, **not
     approved yet**). The inputs are floats and the GPU samples in float, so the spatial maths (texel
     positions, segment distance, proximity, glow weight, the surface test) can be float, computed relative
     to the segment start; tolerances need raising (surface padding 1e-4 → ~1e-3 bricks, `ClearRegion`
     1e-6 → ~1e-3 texels). Absolute times must stay double (sim seconds lose tick resolution in float), or
     subtract the epoch once per segment. On its own it is likely little faster (unmeasured); it matters as
     the step before (b)'s 8-wide AVX rows.

   Measure each with the benchmark on **Internal**.
2. **The whole top table is re-uploaded per new or freed page.** For the asteroid that's about 36,000
   words (146 KB). It was about 14% of the upload bytes while tracing. Fix: upload a dirty range. Low
   priority.
3. **Platforms.** The current build hasn't been run on dx11 in the probe. Metal hasn't been compiled
   (`UpdateBufferRegions` and the new `Painter.fxh`).
4. **No one has confirmed the GPU-decoded glow looks right.** The 14:41 run was "faster"; ask the user
   whether it also looked correct.
5. **5 errors are logged at probe startup** in every run, from before these changes. They are unknown. The
   probe logs to LogServer, not to a file.
6. **Existing dx12 bug, not ours:** `Tr2BufferAL::UpdateBuffer`'s bounds check ignores the offset. The new
   call checks offset + size.
7. **Idea: a cheaper glow decode.** Interpolate the death time across the corners and decode once per
   pixel. It would read fewer words, but brush mixing and dead corners need care.

### Stale docs
- `.scratch` ADR-0004 (CPU resolve) is superseded by the GPU decode.
- `contracts/shader-layout.md` and `painter-api.md` predate PainterData. `painter-api.md` also says `birth`
  where the code takes `age`, and mentions `BindToEffect`, which is gone.
- The probe's `POOL_CAPACITIES` comment still says alive bricks are 16 MB; they're now 8 MB, and the buffer
  is about 88 MB in total.
- The probe report still labels the upkeep "resolve".
- The `.scratch` docs still call the stain layer "scar".
- The `.scratch` docs predate the capsule and the pool's brush table: they have `aim`, the depth window,
  brush indices into a painter's list, and curves in the painter's table.

## Build and test (trinity)

Use `.cmake-build-local-trinitydev`. Its configurations are Debug, TrinityDev, Internal and Release, and
the install prefix is the Frontier `vendor/github.com/carbonengine/trinity/develop`. Give **one
`--target` per cmake call**: several in one call failed with MSB1008.

```
cmake --build .cmake-build-local-trinitydev --config TrinityDev --target trinity_stub
cmake --build .cmake-build-local-trinitydev --config TrinityDev --target trinity_dx11
cmake --build .cmake-build-local-trinitydev --config TrinityDev --target trinity_dx12
cmake --build .cmake-build-local-trinitydev --config TrinityDev --target INSTALL
cmake --build .cmake-build-local-trinitydev --config Internal --target trinity_stub
```

The last one is the optimised stub, for perf. It takes about 2-3 minutes now that the Internal tree
exists.

**Painter tests** (87 pass on 2026-11-23: 37 in `TestPainter`, 6 in `TestPainterPoolCapacities`, 11 in
`TestPainterVisibility`, 9 in `TestPainterSurface`, 8 in `TestPainterShell`, 7 in `TestPainterSurfaceBuild`, 8 in
`TestPainterCoarseStain` and 1 in `TestPainterDebugRender`): build `trinity_stub` and `TrinityPythonTest_stub`, then run the **TrinityDev**
runner. The Debug runner loads the old Debug pyd. Use `TestPainter*`: the older `TestPainter.*` filter skips the
pool-capacity suite. **The runner loads `trinity/TrinityDev/_trinity_stub_trinitydev.pyd`, a copy that isn't
refreshed when the runner itself is up to date** (on 2026-11-23 it was from 11-20). Copy
`trinity/Windows/x64/v145/_trinity_stub_trinitydev.pyd` over it before running.

```
.cmake-build-local-trinitydev/trinity/TrinityDev/TrinityPythonTest_stub.exe --gtest_filter=TestPainter*
```

**AL buffer tests** (28 pass on dx11 and dx12): build `TrinityALTest_dx11` / `TrinityALTest_dx12`, then

```
.cmake-build-local-trinitydev/trinityal/tests/TrinityDev/TrinityALTest_dx11_trinitydev.exe --gtest_filter=Buffer.*
```

**Paint benchmark.** Run it from `.cmake-build-local-trinitydev/trinity/TrinityDev` in Git Bash.
`MSYS_NO_PATHCONV=1` is needed, or the `/flags` get mangled. Set `TRINITYFLAVOR=internal` for the
optimised module (build it first) or `trinitydev`. `V` is the vcpkg triplet directory.

```
V=C:/Users/olafurth/github.com/trinity/.cmake-build-local-trinitydev/vcpkg_installed/x64-windows-145-trinitydev
export MSYS_NO_PATHCONV=1 TRINITYPLATFORM=stub TRINITYFLAVOR=internal PYTHONDONTWRITEBYTECODE=1 \
  BENCH_OUT=<somewhere>/internal.json BENCH_REPEATS=3 \
  PYTHONPATH="<build>/trinity/TrinityDev;<build>/trinity/Windows/x64/v145;<repo>/trinity/python;$V/bin;$V/lib;$V/bin/python;$V/tools/python3/Lib"
./exefile_TrinityDev.exe /inherit /buildflavor=trinitydev /py <repo>/doc/tr2painter-paintbench.py
```

`<build>` is `C:/Users/olafurth/github.com/trinity/.cmake-build-local-trinitydev` and `<repo>` is
`C:/Users/olafurth/github.com/trinity`. The script prints a line per workload and variant, and per-segment
texel and brick counts from a Python copy of `PaintSegment`'s ranges.

**Shader check without Frontier:** compile a scratch `.fx` that calls `PainterSampleVolume` from a ps_5_0
with the Frontier ShaderCompiler (below), using `/I C:/Users/olafurth/github.com/trinity/shaders/include`.

## Frontier side (`D:\perforce\eve-frontier\stream`)

### EveProbe smiley probe (throwaway)
- `packages/benchmarksequencer/voxelasteroid.py` is the `voxel_asteroid` actor.
- `packages/benchmarksequencer/painteractions.py` holds the actions on a model:
  `attach_painter(model, half, texel)` sets `model.painter`, plus the smiley, the hidden scar, clear and
  phases. Its one brush comes from `_get_brush()`; the bounds pad is the scar radius (4 m).
- `evemark/scenes/painter_smiley.yaml`
- `_handle_voxel_asteroid`, `prepare_smiley`, `paint_smiley`, `paint_hidden_scar`, `clear_paint` and
  `painter_phase` were added to `packages/benchmarksequencer/sequencer.py`. That file is `p4 edit`ed in
  the default changelist; never `p4 add` the others.

The scene has 6 phases: 1 no paint (index 0), 2 one hidden scar (empty lookups), 3 traced smiley (10 s),
4 cooling, 5 scars only, 6 instant smiley then cooling. The user removed the shipping-shader asteroid.

The probe consumes trinity from `vendor/github.com/carbonengine/trinity/develop`, which the trinity
INSTALL writes.

```
cd D:\perforce\eve-frontier\stream\evemark
.\launch.bat /scenes=app:/scenes/painter_smiley /windowed /ondeactivate=ignore /triplatform=dx12 /buildflavor=trinitydev /no-platform-check /shadermodel=high
```

- `/shadermodel=high` is needed: the painter code is in High only.
- For optimised numbers, an Internal INSTALL with `/buildflavor=internal` should work
  (`evemark/bin/x64/exefile_internal.exe` exists). This is untried.
- Per-phase engine stats are in `C:\ProgramData\CCP\EVE\SharedCache\results\painter_smiley.yaml`, with the
  platform in `system.yaml`. Both are overwritten each run. Their `sceneDrawcallCount` doesn't count the
  asteroid.

### Painter shader
- Source: `eve/client/res/Graphics/Effect/Managed/Space/SpecialFX/Volumetric/VoxelSurfaceMeshPainter.fx`
  and `VoxelSurfaceImplPainter.fxh`, which calls `PainterSampleVolume( PerObjectPS.PainterIndex, posPaint )`
  and multiplies the drawn scar and glow by `PerObjectPS.PainterFade` (its stain is a proximity, so it
  fades the result rather than the sample). The visualizers `Paint.fx` and `PaintVoxel.fx` call the
  three-argument `PainterSampleVolume( ..., PerObjectPS.PainterFade )`.
- Binaries:
  `eve/client/res/graphics/effect.dx11|dx12/managed/space/specialfx/volumetric/voxelsurfacemeshpainter.sm_lo|sm_hi|sm_depth`.

**Whenever `Painter.fxh` or `PerObjectData.fxh` changes**, do all of these together. A mismatched trinity
and shader draws garbage glow.

1. Copy trinity's file over
   `carbon/client/res/graphics/Effect/include/Carbon/SpaceScene/`. That folder is mapped in the workspace
   but isn't in the depot.
2. Rebuild the binaries of every shader that includes it: `VoxelSurfaceMeshPainter.fx` and the user's
   visualizers `Visualizer/Paint.fx` and `Visualizer/PaintVoxel.fx` (`paint.*`, `paintvoxel.*` next to
   the others under `effect.dx11|dx12/managed/space/visualizer/`), 6 each. `VoxelSurfacePainting.fx`
   includes it too but has no binaries. The numbering is from `carbon/tools/ShaderCompiler/build.py`:
   SHADERMODEL lo=3, hi=4, depth=5; PLATFORM dx11=2, dx12=6. Run the compiler from PowerShell.

   ```
   carbon/tools/ShaderCompiler/bin/ShaderCompiler.exe /single /O3 /define SHADERMODEL <3|4|5> /define PLATFORM <2|6> <fx> <out> /I carbon/client/res/graphics/effect/include
   ```
3. Run the trinity INSTALL.

### Graphite comparison (throwaway; never add to Perforce)
- The extension is `platformtools/graphite/extensions/frontier/compositeasteroidpainter/`. It shows the
  old scar-code asteroid on the left and the Tr2Painter asteroid on the right. A "Paint on" combo mirrors
  strokes to both or one, and `_painted.py` sets `model.painter`. `VoxelPaintedAsteroid.brush` is the brush
  it paints with (`MakeBrush`). With the capsule, its paint reaches `SCAR_RADIUS_M` (4 m) into the rock,
  where the old depth window stopped at 2 m. Since the surface bricks (2026-11-20, later) only bricks the
  surface passes through take paint, so a mined face starts clean, and the list is rebuilt at the next paint
  after the voxel geometry rebuilds.
- The user swaps the trinitydev pyds into `platformtools/graphite/bin/x64`. The older builds were kept as
  `*.pyd.pre-painter.bak`. `_painted.py` and `_window.py` use the stain names, so Graphite needs pyds built
  after the rename.

### Object Painter (throwaway; never add to Perforce)
`platformtools/graphite/extensions/frontier/objectpainter/`, added 2026-11-19 at the user's request. It
paints any space object: ships, structures, anything with a `mesh` and a `painter` attribute.
- **Picking:** while Paint is on, every mouse position of a left-button drag in the Trinity Panel picks
  the object under it with Graphite's own `transform().pickSnappableSurface`, in the scene the panel
  shows (`renderWindow.scene`), and paints that object. Graphite's snap-to-surface makes the same pick on
  every move. Moving onto another object, or off every object, ends the segment on the one before, so no
  segment spans two objects (the user asked for this on 2026-11-19; before, a press picked once and the
  drag stayed on that object). That is trinity's GPU pick (`EveSpaceScene::PerformPicking`), which draws
  with each shader's `Picking` technique and skips shaders without one (`Tr2RenderContext.cpp`,
  `RenderBatchesForPicking`). An object whose shader has no `Picking` technique can't be picked, and the
  window says "no object there"; this happened with the user's white shader on 2026-11-19.
- **Scatter** (2026-11-20, user asked; chose "selected object" and "sweeps"): a button with Strokes (20)
  and Max age (2× glow time). For each object selected in Graphite (`getNonMirroredSelection()`), it
  attaches a painter if needed and, if the hit test is ready, `PaintedObject.Scatter` paints random
  strokes: a ray from outside the painter's box, sliding sideways in half-brush-radius steps along a slight
  curve for 5-20 brush radii, painting hit to hit (a miss or a jump starts a new segment, as a drag does),
  each stroke at one random age. Checked against a sphere stand-in on stub; not yet run in Graphite.
- **Hit test:** each mouse position is raycast against the object's opaque mesh areas with
  `GetAreaIntersectionPointNormalBone`, as Graphite's snap-to-surface does. `PrepareRayCaster` is called
  per object to get the BVH.
- **The painter:** on first use the object gets a painter sized to its padded `GetLocalBoundingBox`, with
  `metresPerUnit = modelScale`. The texel is raised so its top-level table stays within 2^17 words.
- **Brush:** stain colour, glow colour, radii, intensity and time (the depth controls went with the
  capsule, 2026-11-20). One `Tr2PainterBrush` (`_painting.Brush(settings)`) is shared by every painter the
  window made; `ApplySettings` changes it, so glowing paint takes a new glow colour at once. The stain is
  linear rgb premultiplied by its coverage: `stainValue = (r, g, b, 1)`. `Hit` now returns only the point.
- **Shader:** the paint shows only on objects whose shader samples the painter. The user's is the
  visualizer `eve/client/res/Graphics/Effect/Managed/Space/Visualizer/Paint.fx` (white, with stain and
  glow). On 2026-11-19, at the user's request, it got:
  - the scene's sun on the vertex normal, in the screen-space sun shadow map (`CalculateLightness`);
  - an `AmbientLight` parameter, and glow that stays unlit;
  - a `Shadow` technique so it casts shadows;
  - velocity from `Main` (`VELOCITY_BUFFER`, `FinalizeOutputPS`).

  The velocity buffer is bound only in the main pass. The depth pass binds the normal map and the
  outline stencil (`EveSpaceScene::RenderDepthPass`), and Paint.fx's `Depth` still writes zero normals.
  All six variants compile with the Frontier ShaderCompiler.
- **Tests:** `_painting.py` passes a stub smoke test with a fake mesh (28 checks). The window's drag logic
  passes a stub test with stand-ins for Qt and Graphite's services (30 checks: moving between objects and
  off them, a miss, a hit test not yet ready, a foreign painter, failures logged once per drag, picks in
  the panel's scene). Both scripts were in the session scratchpad. The user runs the window in Graphite.
- **Open (waiting on the user):** painting over old stain keeps it, because the stain combines with a
  per-channel max (`CombineStain`). Proposed, not approved: `Tr2Painter.BeginStroke()`/`EndStroke()`. Inside
  a stroke the painter keeps the stroke's own max and the pre-stroke value per touched texel, and writes
  `stroke + before × (1 − stroke.a)`; outside a stroke it stays max. No brush attribute needed; the window
  would open a stroke on press and end it on release.
