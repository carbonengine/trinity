# Painter (Tr2Painter): handoff

## Current state

**Goal.** Paint and stain on any space object, written by the GPU. Stain memory as low as possible, fidelity as high
as possible, level of detail driven by the camera. Old CPU painter docs: `eve-frontier/.scratch/tr2painter/`.

**Files.** `trinity/Painter/Tr2Painter.*` (the painter, set as `painter` on an `EveSpaceObject2` or `EveEffectRoot2`,
which call `UpdateOwner` each frame: owner layout, paintable child meshes' entries, bricks),
`trinity/Painter/Tr2PainterPool.*` (the process-wide buffer, slots, nodes, Splat dispatch; the `Tr2PainterLayout`
records), `trinity/Painter/Tr2Brush.*`,
`EveSpaceObject2::UpdatePainter`, `shaders/include/Carbon/SpaceScene/Painter.fxh` (sampler, buffer layout),
`shaders/Managed/Space/System/Painter.fx` (Splat), `trinity/tests/Python/tests/test_painter.py` (stub tests). Shaders
read `PerObjectPS.PainterIndex` and `PainterFade`; Python gets the pool with `trinity.GetPainterPool()`. Frontier,
untracked: the Graphite tool `platformtools/graphite/extensions/frontier/gpuobjectpainter`, the probe's
`packages/benchmarksequencer/paintergpuactions.py`; consumers are the ship (`ShipTechniquesImpl.fxh`), SimplePbr and
voxel asteroid (`VoxelSurfaceImplPainter.fxh`) shaders and `Visualizer/PaintGpu.fx`, sharing
`Managed/Space/PainterGpuLook.fxh`, still on the old names (`PainterGpu.fxh`, `PainterGpuSampleVolume`, `PainterGpuIndex`).

**How it works.** The caller finds where paint lands and calls `painter.PaintSegment(p0, p1, brush, age=0)` in the
owner's object space (the same point twice for an impact); it returns whether the painter kept an impact or a stroke.
Until the bounds are known the segment waits (at most 1024). Trinity casts no rays (the ray interface and GPU-picking
plan were dropped 2026-12-07). `paintable` child meshes get an entry with their transform to the owner when they
became paintable, so they show the owner-space paint where they were then. Bounds and `metresPerUnit` default to the
owner's box and scale, taken once in `BeginFrame`; `texelSize` defaults to 1 m. Impacts are drawn exactly every frame; strokes are kept on the CPU
and bricks of 8³ texels cache them while shown (the CPU picks slots, Splat writes texels), found through a top-level
table, then `depth` levels of 4³ nodes (256 B; depth at most 7; default 16384 nodes, 4 MB).

**Build and test.** Stub: MSBuild `.cmake-build-local-internal\trinity\trinity_stub.vcxproj /p:Configuration=Internal`
(rerun CMake first: removed files); tests: `TrinityPythonTest_stub --gtest_filter=TestPainter*`. Shaders: Frontier's
`carbon\tools\ShaderCompiler\bin\ShaderCompiler.exe /single /O3 /define SHADERMODEL 3|4|5 /define PLATFORM 2|6`.

**State (2026-12-07).** Built by the user and working: the painter on its owner, `EveChildMesh.paintable`, per-mesh
entries, `PaintSegment` (the ray interface is gone), the stub tests, the Graphite tool and the probe (both hit-test in
Python). Hooking the painter into the Frontier game client waits until the user brings it up.
- **Next:** move the Frontier consumers to the new names.

## Known issues (from a review, not fixed)

- (a) While the Splat effect can't run (shader not loaded), `RunFrame` still paints strokes, so `m_segments`, `m_hits`
  and `m_dirtyPalettes` keep growing across level switches and dropped painters until it loads.
- (b) Time spent hidden counts toward the 1 s delay before going coarser, so a painter shown again after a long hide may
  go coarser on its first frame back.
- (d) A mesh's entry keeps its transform from when it became paintable, keyed by the child's pointer: a child freed and
  another made at the same address within a frame would take the old one's. Non-`EveChildMesh` children (instanced
  meshes) still inherit the index; child transforms are the local ones (`ComputeLocalTransform`), without transform
  modifiers.
- (f) Segments waiting for the bounds hold their brush, so a brush changed while they wait paints them as changed.

## Level of detail (design)

- **Input.** For each view that shows the painter, `EveSpaceObject2::UpdatePainterVisibility` computes metres per pixel
  at the nearest point of the sphere it judged: `max(|centre - viewPos| - radius, zNear) / frustum.m_halfWidthProjection`.
  It keeps the smallest value across views until `UpdatePainter` reads it. The owner passes it on with
  `ReportMeasuredVisibility( shown, metresPerPixel )`. Children run before the views, so the value is a frame old.
- **Level.** The texel is `texelSize * 2^level`, so `texelSize` is the finest texel. The wanted level is
  `floor(log2(metresPerPixel * pool.texelPixels / texelSize))`, clamped to [0, MAX_LEVEL]. `texelPixels` is how many
  pixels one texel may span, 1 by default.
  - Without a report the wanted level is 0.
  - The painter goes finer at once. It goes coarser only after wanting to for a second, with a quarter-level margin.
  - A hidden painter keeps its level.
- **Switch.** The painter drops its bricks, rebuilds its grid at the new texel and paints its strokes again. Strokes
  and impacts are kept. The table is allocated for level 0. A coarser level caps its top-level table at level 0's entry
  count (`MakeGrid`'s `maxTopEntries`), taking a deeper tree where it would need more, so the table never moves (the
  owner's index stays valid for the frame).
- **Small stains.** A stroke's stain radius is raised to at least √3/2 of the texel, so it always marks a texel. At
  the distance a level is chosen for, that is about a pixel.

## Compact stain (built 2026-11-26, not yet compiled or run)

- **Slot.** 136 words, 544 B a brick (was 1 KB; 288 B before the distances). Words 0-7 are a palette of 16 entries of
  16 bits (type and expiry step, as a texel was); entry 0 is never used. Words 8-71 are 4-bit indices, word 8 + y + 8z
  holding the x-row of 8 texels. Words 72-135 are 4-bit distances laid out the same way.
- **Distances (2026-11-27, against the blocky edges).** A texel holds its distance to its stain's edge in texels,
  clamped to [-1, 1], as round(7d) + 7. Splat also writes texels up to a texel outside a stroke, where no stain covers
  them and no nearer edge reaches; over a stain of the same type it keeps the nearer distance, so strokes join. The CPU
  doesn't change: a brick with no texel inside the stroke needs no fringe, as no edge crosses it. The sampler
  interpolates each type's distance (other types and empty texels count as 1) and takes the type it is deepest in,
  returning `stainDistance` and `stainFade` in place of `stainWeight`. Frontier's `PainterGpuLook.fxh` makes the edge
  ragged with value noise (±0.4 texel) and anti-aliases it with `fwidth`.
- **The CPU keeps each slot's palette** (`Tr2PainterPool::Slot`: values, exact expiries, `assigned` and `clear`
  masks, a dirty flag). `AssignPaletteEntry`, called by `PaintBrick`:
  - First empties entries that have expired, so their steps can't come round on the clock while the brick lives.
  - Then takes the entry with the same type and step, else an empty one, else (all 15 live) the same-type entry that
    expires last, raising its expiry (`paletteMerges`), else the entry that expires soonest (`paletteEvictions`).
  - Reusing an entry texels point at adds it to `clear`. `TakeSlot` sets `clear` to every entry.
  - Dirty palettes go up with the frame's other uploads, before Splat, which writes only words 8-135.
- **Splat input.** Job word 5 is the `clear` mask. A list word is the segment's word offset with its entry in bits
  28-31; the input must stay under 2^28 words. Segments are 7 words (the stain moved to the list).
- **Stale segments.** A `Hit` records its entry, and `stales`: the entries it reassigned, or every entry for a slot's
  first paint. `Splat` walks each brick's hits from the last back and leaves out those whose entry a later hit made
  stale, so paint queued before an entry or slot changed hands doesn't take on the new stain.
- **Failed Splat.** The input being too large, or failing to create or upload it, sets `m_bufferLost`: the painters
  paint their strokes again next frame, since the palettes already changed.
- **Splat pass.** `[numthreads( 1, 8, 8 )]`, a thread per x-row: empties the cleared entries' texels (all of them for
  a new slot), then writes each segment's entry and distance, segment by segment.
- **Sampler.** Reads the 4 index rows and 4 distance rows the 8 corners need, then each corner's palette entry.

## Log

- 2026-12-04 (step 4): per-mesh entries. `PainterIndex` now points at a 13-word `PainterMeshEntry` in the table
  region (mesh-to-grid rows, then the header index); `PainterSampleVolume` loads it, takes `posObj` into the grid and
  samples there. `Tr2Painter::m_meshEntries` holds the owner's (identity, always) and one per paintable child mesh with
  geometry, its transform when first seen; `SyncMeshEntries` (from `PrepareSurface`) adds and drops them, they are
  placed with the table and freed with it, and uploaded after the header. Hits go into the grid through their mesh's
  entry. Owners and paintable child meshes get their index from `GetSampleIndex` via `IEveSpaceObject2::GetPainterIndex`.
  Test table words include the owner's entry.
- 2026-12-04 (step 3): `EveChildMesh.paintable` (off by default). `EveChildGeometry` gained `paintable`, set by
  `EveChildMesh::CollectOwnedGeometry`; `UpdateOwner` takes the owner's children and keeps the paintable opaque
  geometry with its current transform; `PrepareSurface` regathers when the geometry list changes, else takes the new
  transforms (`m_ownerMesh`/`m_surfaceMesh` gone; geometry that failed is kept without areas). A non-paintable child
  mesh zeroes its inherited `painterIndex`.
- 2026-12-04 (step 2): the stroke is cast at its two ends only. `SweepBeam`, `Beam::Cast`/`Moves`,
  `RayHit::joined`, `MAX_SWEEP_SPLITS` and `SWEEP_TOLERANCE` are gone; `RayHit` gained the hit's `distance` in the
  caster's space, from which `PaintBeam` measures the gap between the hits against the gap between the rays (the
  user picked this over a fixed number of radii, which would break long strokes on a flat face).
- 2026-12-04: the user moved the painter back onto its owner. `EveChildPainter` became `trinity/Painter/Tr2Painter.*`,
  no longer a space-object child: `painter` attributes on `EveSpaceObject2` (`UpdatePainter`, before the children,
  which still inherit the index) and `EveEffectRoot2` (box surface, fade 1, no visibility reports) call
  `UpdateOwner(objectToWorld, boxMin, boxMax, mesh)`. The surface is the owner's main mesh only; the 12-03
  `CollectRaycastGeometry` split was reverted. `ReportMeasuredVisibility` keeps the last metres per pixel when no view
  measured. In Graphite, `posObj` on a child mesh is to be checked (a shader read says it is the child's own space).

- 2026-12-03 (later): the paint interface became rays, at the user's request. The argument is a new `Tr2BrushStroke`
  (start and end positions and directions). `pool.PaintRay(stroke, brush, age=0)`, in world space, replaces
  `pool.PaintSegment`; `painter.PaintLocalRay(stroke, brush, age=0)`, in the owner's object space, is new. Painters cast
  at their owner's opaque geometry from `EveSpaceObject2::CollectRaycastGeometry` (split out of the damage filter's
  `CollectOccluders`; `DamageFilterOccluder` became `EveRaycastGeometry`), or at their bounds box (the user's option
  (b): no owner, no meshes, or an owner that isn't an EveSpaceObject2; the stub tests cast at it). The nearest hit wins
  and back faces block. `PaintBeam`/`SweepBeam` join hits on one painter within `SWEEP_TOLERANCE` (0.25) of the
  brush's smallest radius and split at most `MAX_SWEEP_SPLITS` (5) times. `PaintLocalRay` strokes wait in
  `m_pendingRays` (1024, oldest dropped) until `PrepareSurface` is true, painted then or in `BeginFrame`; `Clear` drops
  them, `RebuildGrid` keeps them. `test_painter.py` casts rays at bounds boxes (new `TestPainterRays`,
  `TestPainterLocalRays`). Frontier: `paintergpuactions.py` lays the smiley out as ray origins and paints with
  `PaintRay` (`sequencer.py`'s `add_painter` no longer raycasts); the Graphite tool paints a drag with `PaintRay` from
  the last mouse ray to the new one and Scatter with `PaintLocalRay`. Not compiled.
- 2026-12-03: the layout's records became structs at the user's request, so a field can be added without working out
  word offsets, and the remaining constants were grouped (limits, bricks and nodes, stain, records, what the shaders
  repeat). `Tr2PainterLayout::PoolHeader`, `PainterHeader`, `DrawnImpact`, `StainSlot`, `SplatJob` and `SplatSegment`
  replace the `PoolHeaderWord` enum, `PAINTER_DEPTH`, `FloatBits` and the hand-counted sizes. Word counts come from
  `sizeof` (`WordsOf`; `HEADER_WORDS` is now `POOL_HEADER_WORDS`), and the impact fields EveChildPainter uploads on
  their own come from `offsetof` (`PAINTER_IMPACT_START`, `PAINTER_IMPACT_COUNT`). Palette entries are packed with
  `PackPaletteEntry`/`PaletteEntryType`. The `DEFAULT_*` constants became the pool members' initialisers. The shaders
  copy each record field for field (`PainterPoolHeader`, `PainterHeader` and `PainterImpact` in `Painter.fxh`;
  `SplatJob` and `SplatSegment` in `Painter.fx`) with loaders that read the fields in order. The stain slot is
  `PAINTER_STAIN_PALETTE`/`_INDICES`/`_DISTANCES`, read through `PainterPaletteEntry` and its `Type`/`Step` helpers.
  `static_assert`s on the word counts and the stain slot's offsets catch a change made on the C++ side only.
  `Tr2PainterPool::Upload` copies bytes, so it accepts the structs. The sampler now reads all 12 words of an impact
  before the distance test, where it used to read 7 and then 5 more on a hit. Not compiled.
- 2026-11-30 (later): the old Tr2Painter removed at the user's request, and this painter took the main names
  (`Tr2GpuPainterPool` → `Tr2PainterPool`, `Tr2GpuPainterLayout` → `Tr2PainterLayout`, `trinity/PainterGpu/` →
  `trinity/Painter/`, `PainterGpu.fxh/.fx` → `Painter.fxh/.fx`, `PainterGpuData/Input` → `PainterData/Input`,
  `PAINTER_GPU_*` → `PAINTER_*`, `PainterGpuSample[Volume]` → `PainterSample[Volume]`, `GetGpuPainterPool` →
  `GetPainterPool`, `Trinity/PainterGpu/*` → `Trinity/Painter/*`, `AttachGpuPainter` → `AttachPainter`, tests
  `TestGpuPainter*` → `TestPainter*` in `test_painter.py`). `PerObjectPS.PainterIndex` is now this painter's index
  and `PainterGpuIndex` is gone; `PainterIndex` and `PainterFade` keep their offsets. What it used from the old
  painter moved over: `BRICK_TEXELS`, `BRICK_SPAN`, `NO_SLOT`, `MAX_BUFFER_WORDS`, `DEFAULT_TABLE_WORDS`, `FloatBits`
  and `IndexRange` into `Tr2PainterLayout`, the segment distance into `EveChildPainter.cpp`, the screen fade into
  `EveSpaceObject2.cpp` (`GetPainterFade`). Gone with it: `EveSpaceObject2.painter` and `EveEffectRoot2.painter`, the
  painter debug views, `Tr2BackgroundJob`. Not compiled.
- 2026-11-30: painters take their owner's box and scale (user's call: tools and probes keep trinity's defaults, which
  stay editable). No padding: the sampler's corners and `MakeGrid`'s extra brick cover the box's faces, and
  `BrickRange`/`ReachesBounds` add the radii. Taken once, as an animated ship's box moves every frame; paint on surface
  outside the box it took (another mesh LOD, dynamic bounds) is cut off. New pool property `stainFadeTime`; 4 stub tests
  in `TestGpuPainterOwnerLayout` (owner an EveEffectRoot2). The probe went down to `add_painter`/`paint` (report, phases,
  LOD and hidden/shown checks removed; the `start_measurement` percentile lists dropped, as evemark's Full/Teamcity
  captures pass them into `StatsCapture`'s `name`). Not compiled or run yet.
- 2026-11-27: the probe's asteroid `build` now waits for its Tr2VoxelGeometry to build (a procedural geometry has no
  raycaster to wait on and isn't in motherLode, so the rock and belt09 smileys missed every ray). Deferred: the
  `Tr2ProceduralGeometryProvider : BuildCmf failed` errors are superseded builds that `StaticRunBuild` logs before
  `StaticBuild` sees the cancel; a one-line `!build.cancel` check would silence them.
- 2026-11-27: the probe's voxel asteroid no longer uses spacecomponents (user rule: probes test trinity through as
  thin a Python layer as possible; client res files are fine, client code isn't). Its hits came from the server's
  voxel resolve snapped to the client mesh skin, not the drawn rock, the likely cause of the gappy smileys. Now
  a seeded noisy sphere in a Tr2VoxelGeometry (250-410 m across), hit with `MeshRaycaster` on the drawn mesh;
  `voxel_asteroid` takes `name, dim, seed, look, texel_size`. The client rock shader (`VoxelGeometryPainter.fx`)
  can't be used: it needs the volume and palette textures only client code builds.
- 2026-11-27: painting moved to the pool, in world space (user's call: one scene, no target-only filter). Impacts are
  now limited to the bounds too; a painter with invalid bounds is skipped instead of raising. Tests that paint more
  than one painter place them `APART`; new `TestGpuPainterWorldSpace` (overlapping painters, and a ship's `modelScale`
  through `EveSpaceScene.UpdateScene`). Not compiled or run yet.
- 2026-11-27: `Trinity/PainterGpu/*` blue statistics, and the EveProbe scene `painter_gpu_probe` (a smiley each on
  1 ship, 10 ships, 1 asteroid and 10 asteroids, then a LOD check per section). A painter only changes level while its
  owner is drawn over EveSpaceScene's 100 px low-detail threshold, so a ~170 m ship stays at level 2 or finer and a
  ~600 m asteroid at level 4 or finer while its paint shows (texelPixels 1). Not compiled or run yet.

- 2026-11-26: nodes shrunk from 8³ entries (2 KB) to 4³ (256 B), default nodes 4096 -> 16384 (4 MB). Test depths:
  make_painter 1, make_large_painter 3 (was 2), the 20000-unit painter 5 (was 3). Not compiled or run yet.
- 2026-11-26: compact stain, a 15-entry palette per slot and 4-bit texels (288 B a brick); 3 palette stub tests. Not
  compiled or run yet.
- 2026-11-26: fixed texel with the node tree (option 2). The surface test was removed. 45 stub tests.
