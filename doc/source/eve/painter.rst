Painter
=======

The painter keeps paint that brush strokes leave on a space object: scorch marks, mining scars, laser burns. A
``Tr2Painter`` belongs to one mesh, its owner: an ``EveSpaceObject2``, for its own mesh, or an ``EveChildMesh``. It
holds paint in the mesh's object space. The mesh's shaders sample it with ``PainterSampleVolume``.

Each painted segment leaves two kinds of paint, set by its ``Tr2Brush``:

- An **impact**: drawn exactly by the shaders for a short time (the brush's ``time``), as a color or as a damage
  type with an age.
- A **stain**: a type that stays until it expires (the brush's ``stainTime``, at most the pool's ``maxStainTime``).
  The painter keeps each stain as a stroke on the CPU, and the GPU caches the strokes in bricks of texels.

All painters share one process-wide ``Tr2PainterPool``, which holds the GPU buffer and decides who gets room in it.

The code lives in ``trinity/Painter/`` (``Tr2Painter``, ``Tr2PainterPool``, ``Tr2Brush``, ``Tr2PainterImpacts``), the
shader side in ``shaders/include/Carbon/SpaceScene/Painter.fxh`` and ``shaders/Managed/Space/System/Painter.fx``.
``trinity/tests/Python/tests/test_painter.py`` shows working Python usage.

Setting up from Python
----------------------

Turn on a mesh's ``paintable`` (the default is ``False``). The mesh then makes a painter, which takes its bounds and
``metresPerUnit`` from the mesh, so nothing else needs setting: ::

    import trinity

    ship.paintable = True           # an EveSpaceObject2, for its own mesh, or an EveChildMesh
    painter = ship.painter          # its Tr2Painter

    pool = trinity.GetPainterPool() # the process-wide Tr2PainterPool

``painter`` is read-only, and ``None`` while ``paintable`` is ``False``. Turning ``paintable`` off removes the painter
and its paint. ``paintable`` is saved with the object; the painter and its settings aren't.

The mesh puts its index in ``PerObjectPS.PainterIndex``, and in ``PerObjectPS.PainterFade`` a fade from its size on
screen.

Paintable child meshes
~~~~~~~~~~~~~~~~~~~~~~

Each ``EveChildMesh`` has its own ``paintable`` and its own painter, independent of its parent's. Its paint shows only
on its opaque areas. The paint is in the mesh's space, so it moves with the mesh. An ``EveEffectRoot2`` has no painter;
turn on ``paintable`` on its child meshes.

Instanced child meshes (``EveChildInstancedMeshes`` and ``EveChildInstanceMeshRenderer``) and smart lights
(``EveChildSmartLightSet`` and its groups, ``EveSmartLightMesh`` included) are not supported: they have no
``paintable``. An ``EveChildMesh`` whose mesh is a ``Tr2InstancedMesh`` has it, but isn't supported either.

Tr2Painter attributes
~~~~~~~~~~~~~~~~~~~~~

.. list-table::
    :header-rows: 1
    :widths: 18 10 12 60

    * - Name
      - Type
      - Default
      - Meaning
    * - ``boundsMin``, ``boundsMax``
      - float3
      - empty
      - Box paint can reach, in the mesh's object space; a segment that misses it leaves no paint. While the box has no
        volume it becomes exactly the owner's local bounding box. At each pool update it grows, with a margin, to hold
        that box, and never shrinks. Set it to make the box larger; set an empty box to fit the owner
        again. Not persisted. Changing it keeps the paint; setting an empty box clears it.
    * - ``metresPerUnit``
      - float
      - 0
      - Object units to metres. At 0 the painter takes its owner's scale (the largest axis of its world transform) at
        the first pool update after the owner's, and keeps it. A painter without an owner needs it set. Setting 0
        clears all paint.
    * - ``texelSize``
      - float
      - 1
      - Metres per stain texel at level 0, the finest, whatever the size of the bounds. Changing it keeps the paint.

Tr2Brush attributes
~~~~~~~~~~~~~~~~~~~

Lengths are metres and times are seconds. Any number of painters can share a brush.

.. list-table::
    :header-rows: 1
    :widths: 15 15 10 60

    * - Name
      - Type
      - Default
      - Meaning
    * - ``radius``
      - float
      - 1.0
      - Metres from the segment an impact reaches.
    * - ``falloff``
      - float
      - 1.0
      - Exponent on an impact's weight ``(1 - d / radius)``, ``d`` being the distance to the segment. 1 is linear.
    * - ``time``
      - float
      - 4.5
      - Seconds an impact lasts. 0 leaves no impact.
    * - ``brushType``
      - int
      - 0
      - 1 to 255: impacts are that damage type, which the material shades by their age. 0: impacts are a color.
    * - ``color``
      - ``Tr2CurveColor``
      - None
      - A color impact's color over its life, from 0 (painted) to 1 (ended), evaluated every frame. None fades from
        white to black.
    * - ``stainRadius``
      - float
      - 2.8
      - Metres from the segment a stain reaches.
    * - ``stainType``
      - int
      - 1
      - 1 to 255: the stain's type, which the material shades. 0 leaves no stain.
    * - ``stainTime``
      - float
      - 600.0
      - Seconds a stain lasts, at most the pool's ``maxStainTime``. It fades out over the pool's ``stainFadeTime``
        before then.

Painting
--------

Paint the mesh that was hit with its painter's ``PaintSegment(p0, p1, brush, age=0)``. ``p0`` and ``p1`` are in the
object space of the root object, the ``EveSpaceObject2`` or ``EveEffectRoot2`` the mesh is on, also for a child mesh:
its painter converts them to the mesh's space, with the mesh where it was at the last pool update. The painter does
not pick or ray cast: the caller finds where the paint lands (a pick, a ray cast, a hit from the simulation) and passes
the segment. A brush that reaches two meshes paints only the one whose painter is called.
Texels within the brush's radii of the segment take its impact and stain. ::

    brush = trinity.Tr2Brush()
    brush.radius = 2.0
    brush.time = 10.0
    brush.stainRadius = 3.0
    brush.stainType = 1
    brush.stainTime = 60.0

    # A single hit: both ends at the same point. mesh is the mesh that was hit
    mesh.painter.PaintSegment(hitPos, hitPos, brush)

    # A beam, a continuous hit such as a laser held on a surface: one segment a frame, from last frame's hit point to
    # this frame's
    mesh.painter.PaintSegment(lastHitPos, hitPos, brush)

An impact is a color unless the brush has a ``brushType``. Its color is optional: without a ``color`` curve it fades
from white to black over the impact's life. A curve sets it, from 0 (painted) to 1 (ended): ::

    # An orange glow that fades out
    color = trinity.Tr2CurveColor()
    color.AddKey(0.0, (1.0, 0.5, 0.1, 1.0), trinity.Tr2CurveInterpolation.LINEAR)
    color.AddKey(1.0, (0.0, 0.0, 0.0, 0.0))
    brush.brushType = 0
    brush.color = color

The shaders add the color impacts reaching a pixel into ``impactColor`` (see below). A damage-type impact
(``brushType`` 1 to 255) has no color: the material shades it by its age.

``PaintSegment`` returns whether the painter kept an impact or a stroke. It returns ``False`` when the segment misses
the bounds, when nothing it leaves still shows at its age, and while the segment waits for the bounds. Until the owner
has updated with a box, segments wait and are painted at the first pool update that has the bounds. At most 1024
segments wait; more drop the oldest.

It raises ``ValueError`` when ``p0`` or ``p1`` isn't finite, the brush is None, its ``brushType`` or ``stainType`` is
outside 0 to 255, or the age isn't finite.

Beams and merging
~~~~~~~~~~~~~~~~~

A beam is a continuous hit, such as a laser held on a surface. The caller paints it as one segment a frame, from last
frame's hit point to this frame's. The painter merges them, so a held beam stays a few records rather than one a frame:

- A stroke that continues the last stroke's line, with the same stain, lengthens that stroke. Joints are dropped while
  their distances from the line sum to at most an eighth of a level 0 texel.
- An impact of the same brush as the latest one merges into it when both its ends are within 3% of a radius of the
  latest (the latest is painted again and takes the later birth), or when it starts where the latest ends, the
  distances of the dropped joints from the line sum to at most 3% of a radius, and it was painted within 0.2 s of the
  latest.

The sums keep a curve a curve: a beam held still on a rotating object draws an arc, which becomes several records.

Paint with an age
~~~~~~~~~~~~~~~~~

``age`` is the seconds since the segment was painted; the paint is stamped with the current time minus the age.
Use ``age = now - hitTime`` for hits that arrive late from the server, or to replay a backlog when an object comes into
view. Impacts and stains that would already have ended are not kept. Negative ages count as 0.

Clearing
~~~~~~~~

``painter.Clear()`` removes all paint, segments waiting for the bounds included, and frees all bricks.

Showing paint in a shader
-------------------------

Include ``Carbon/SpaceScene/Painter.fxh`` and call: ::

    PainterSample PainterSampleVolume( uint painterIndex, float3 posObj, float fade );

Pass ``PerObjectPS.PainterIndex``, the position in the mesh's space and ``PerObjectPS.PainterFade``. Nothing needs
binding: the engine registers ``PainterData``. Use the undisplaced position, or the paint drifts with the displacement.
Where nothing is painted, and when the index or the fade is 0, it returns zeros and a stain distance of 1.

``PainterSample`` holds:

.. list-table::
    :header-rows: 1
    :widths: 20 10 70

    * - Field
      - Type
      - Meaning
    * - ``impactColor``
      - float4
      - The color impacts reaching the position, added up, each weighted by ``(1 - d / radius)^falloff``. Add
        ``.rgb`` to emission.
    * - ``brushType``
      - uint
      - The damage type (the brush's ``brushType``) of the typed impact reaching the position most strongly; 0 for none.
    * - ``impactAge``
      - float
      - That impact's age as a fraction of its time, 0 to 1.
    * - ``impactWeight``
      - float
      - That impact's weight.
    * - ``stainType``
      - uint
      - The stain type the position is deepest in; 0 for none.
    * - ``stainDistance``
      - float
      - The distance to that stain's edge in texels, negative inside, in -1 to 1 (1 where there is none). It is smooth
        across texels.
    * - ``stainFade``
      - float
      - How much of the stain is left as it fades out, 0 to 1.

The fields are already multiplied by the fade. The material decides what the types look like: a ``stainType`` is a
look such as scorch or bare rock, a ``brushType`` is a damage effect that changes with ``impactAge``. Take the stain
where ``stainDistance`` is under 0, anti-aliased with its ``fwidth``.

No shader in this repo samples the paint yet. A minimal pixel shader fragment, built from the ``PainterSample``
documentation: ::

    #include "../../../include/Carbon/SpaceScene/Painter.fxh"

    // posObj: the undisplaced position in the mesh's space
    PainterSample paint = PainterSampleVolume( PerObjectPS.PainterIndex, posObj, PerObjectPS.PainterFade );

    // Stain: covered where the distance is under 0, with an anti-aliased edge
    float edge = max( fwidth( paint.stainDistance ), 1e-4 );
    float stain = saturate( 0.5 - paint.stainDistance / edge ) * paint.stainFade;
    if( paint.stainType == 1 )
    {
        albedo = lerp( albedo, ScorchColor.rgb, stain );
    }

    // Typed impact: a heat glow that cools over the impact's life
    if( paint.brushType == 1 )
    {
        emission += HeatColor.rgb * paint.impactWeight * ( 1.0 - paint.impactAge );
    }

    // Color impacts
    emission += paint.impactColor.rgb;

The include path is relative to the effect file; adjust the number of ``..`` to its folder.

Level of detail
---------------

A painter's stain texel follows the camera. It is ``texelSize * 2^level``, with ``level`` from 0 (the finest) to 8.
Each pool update, hidden or not, the painter takes the coarsest level whose texel spans at most the pool's
``texelPixels`` pixels where the owner is nearest the camera, or a coarser one when that one's bricks don't fit in the
pool (see below). Without a report it uses level 0.

``pool.SetTexelPixels(texelPixels)`` sets that limit (default 1; it must be above 0 and finite). Larger values take
fewer bricks; smaller ones give sharper stains. Painters move to the level it asks for, or a coarser one that fits, at
their next update.

A level change drops the painter's bricks and paints its strokes into new bricks of the new texel. Hidden painters
follow the level too, so they are at the right level when they show again.

Memory budget
-------------

The pool keeps everything in one structured buffer (``PainterData``) of 32-bit words:

- a 3-word pool header;
- the **units**, 66 words (264 B) each, each holding a brick's stain or a node of a painter's tree;
- the **table region**, for each painter's 10-word header, its top-level table (at most 512 entries) and the 13-word
  entry its mesh samples it through;
- the **impact region**, for the impacts drawn each frame (12 words each) and, per painter drawing any, a cell grid of
  516 words and its index list (a word per cell an impact reaches).

``pool.SetCapacities(units, tableWords, impactWords)`` sets the sizes. The defaults and the buffer they need:

.. list-table::
    :header-rows: 1
    :widths: 25 20 25 30

    * - Region
      - Default
      - Words
      - Bytes
    * - Pool header
      - --
      - 3
      - 12
    * - Units
      - 61440
      - 61440 × 66 = 4,055,040
      - 16,220,160 (15.47 MiB)
    * - ``tableWords``
      - 262144 (2^18)
      - 262,144
      - 1,048,576 (1 MiB)
    * - ``impactWords``
      - 131072 (2^17)
      - 131,072
      - 524,288 (0.5 MiB)
    * - Total
      -
      - 4,448,259
      - 17,793,036 (16.97 MiB)

``SetCapacities`` returns ``False`` and logs an error while any painter holds a table, for 0 units, or when the buffer
would need more than 2^27 words. Set it before painting, or clear the painters first.

Each painter also draws at most its newest 256 impacts a frame. On the CPU, each stroke takes 32 B.

Memory used, at the default capacities
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``PainterData`` is created whole at the first pool update with a painter, and it neither grows nor shrinks with the
paint. The Splat pass's three input buffers start at 1024 elements each and
double to fit the busiest frame; they are kept,
not shrunk.

.. list-table::
    :header-rows: 1
    :widths: 30 20 20 30

    * - What
      - Minimum
      - Maximum
      - Notes
    * - ``PainterData`` (GPU)
      - 0
      - 17,793,036 B (16.97 MiB)
      - 0 until the first painter exists, then the full size.
    * - Splat segments (GPU), 28 B each
      - 0
      - 114,688 B
      - At most 4096 strokes are painted a frame, so 4096 segments.
    * - Splat jobs (GPU), 28 B each
      - 0
      - 1,835,008 B
      - A job per brick painted this frame, at most one per unit: 61,440, rounded up to 65,536.
    * - Splat lists (GPU), 4 B each
      - 0
      - No fixed limit
      - A count per job and an entry per brick a stroke reaches; grows with the busiest frame.
    * - Unit records (CPU), about 80 B per unit
      - 4.7 MiB
      - 4.7 MiB
      - Allocated with the pool, painters or not: a 64 B slot record (64-bit builds), a 12 B node record and a
        4 B free-list entry per unit.
    * - Node entries (CPU), 256 B per node
      - 0
      - 15 MiB
      - Kept for as many nodes as were ever in use at once; the maximum is every unit a node, far more than paint
        uses.
    * - Strokes (CPU), 32 B each
      - 0
      - No fixed limit
      - Kept until they expire.

On the GPU, then, the pool takes nothing until a painter exists. Once a painter has painted, it takes at least
17,854,476 B (``PainterData`` and the three input buffers at 1024 elements). It takes about 19.7 MB plus the lists once
a frame has painted the most bricks and strokes the defaults allow.

When room runs short
~~~~~~~~~~~~~~~~~~~~

Cost grows with the painted area and with the size on screen, since larger objects take finer levels. The pool keeps
itself from filling in several ways:

- **Coarser levels.** Each update the pool ranks the painters with paint that a view sees by their owners' size on
  screen, biggest first. Each takes the finest level that fits in what the ones before it leave of 3/4 of the units,
  but none finer than its metres per pixel ask for.
- **Fade-out by size on screen.** The size of the first painter that doesn't fit even at the coarsest level becomes
  ``fadeOutPixels`` (0 while all fit). Owners at or below that size fade their paint out fully, so their painters give
  up their room. The paint fades in above ``max(lowDetailThreshold, fadeOutPixels)`` over a quarter of the way from the
  scene's low detail threshold to the medium one, as the owner's SH lighting does. At or below the low detail threshold
  no paint shows, whatever ``fadeOutPixels`` is.
- **Hidden painters hold nothing.** A painter whose paint no view shows frees its table and bricks. Its strokes wait, and
  are painted again when it is shown.
- **Taking bricks.** When a painter needs units and too few are free, the pool takes all the bricks of the painter
  smallest on screen, if it is at least 1.5 times smaller. That painter keeps its strokes, which wait for room.
- **Strokes wait.** When no painter that much smaller holds bricks, the stroke waits. The pool paints strokes biggest on
  screen first, at most 4096 strokes a frame; once one painter finds no room, the painters after it wait too.

Higher resolutions make every object bigger on screen, so painters ask for finer levels, and more of the smaller ones
get a coarser level than they ask for, or fade out. The
knobs are the capacities (``SetCapacities``) and ``texelPixels`` (``SetTexelPixels``).

Stain times
~~~~~~~~~~~

``pool.SetStainTimes(maxStainTime, fadeTime)`` sets the longest a stain lasts (default 600 s) and how long it fades
out before it expires (default 30 s; 0 for none). Stain times are counted in whole steps of ``maxStainTime / 120``, 5 s
at the default. It returns ``False`` and logs an error when ``maxStainTime`` changes while any painter holds bricks.

Visibility
----------

The pool updates every painter once a frame. Space scenes do this with sim time. Before each update the owner reports
what its views saw, as ``ReportVisibility(shown, metresPerPixel, pixelDiameter)`` does:

- ``shown``: whether any view shows the paint, that is, whether its fade is above 0 in any view.
- ``metresPerPixel``: the metres a pixel spans at the owner's nearest point, the smallest over the views it is visible
  in, shown or not. It sets the level. 0 keeps the last measure.
- ``pixelDiameter``: the owner's diameter on screen in pixels, the largest over those views. It sets the ranking and
  ``fadeOutPixels``.

An ``EveSpaceObject2`` reports its own visibility and size on screen, without its children, and an ``EveChildMesh`` its
own, not its parent's. A mesh's painter is hidden while no view sees the mesh. A painter without an owner that nothing
reports on counts as shown.

Without a scene (tests and tools), nothing gives a mesh's painter its bounds or shows it. Make a painter without an
owner instead, and set its bounds and ``metresPerUnit``. Call ``ReportVisibility`` yourself if needed, and
``pool.Update(now)`` to run the frame's work. ``now`` is the current time in seconds; new paint is stamped with it.
Don't call ``Update`` while a space scene renders: the scene already does. ::

    pool = trinity.GetPainterPool()
    painter = trinity.Tr2Painter()
    painter.metresPerUnit = 1.0
    painter.boundsMin = (0.0, 0.0, 0.0)
    painter.boundsMax = (64.0, 64.0, 64.0)
    painter.PaintSegment(p0, p1, brush)
    pool.Update(now)
    print(painter.strokeCount, painter.brickCount)

Stats and debugging
-------------------

Read-only properties of ``Tr2Painter``:

.. list-table::
    :header-rows: 1
    :widths: 20 80

    * - Name
      - Meaning
    * - ``bufferIndex``
      - Where the painter's header starts in ``PainterData``; 0 while there is nothing to sample. Shaders don't take
        this index but ``PerObjectPS.PainterIndex``, the mesh's entry, which points at the header.
    * - ``brickCount``
      - Bricks holding a stain slot.
    * - ``strokeCount``
      - Strokes kept: segments' stain that hasn't expired.
    * - ``impactCount``
      - Impacts that haven't ended.
    * - ``depth``
      - Levels of nodes from the top-level table to a brick, the pages included; 0 while the bounds aren't valid.
    * - ``level``
      - The level of detail, 0 to 8.
    * - ``texel``
      - The stain texel at the current level in metres, ``texelSize * 2^level``; 0 while the bounds aren't valid.

Read-only properties of ``Tr2PainterPool``: ``maxStainTime``, ``stainFadeTime``, ``texelPixels`` and
``fadeOutPixels``.

The pool's statistics are blue statistics, named ``Trinity/Painter/`` and the name below:
``blue.statistics.Find("Trinity/Painter/Segments").value`` is the value at the end of the last frame.

These count or time one frame, and start again from 0 at the next. Add them up over frames for totals.

.. list-table::
    :header-rows: 1
    :widths: 30 70

    * - Name
      - Meaning
    * - ``PaintTime``, ``UpdateTime``
      - CPU time of paint calls and of the pool's update, in seconds.
    * - ``Segments``
      - Segments going into bricks, new or painted again.
    * - ``SplatBricks``
      - Bricks the Splat pass painted.
    * - ``BytesUploaded``
      - Bytes sent to the GPU.
    * - ``DroppedPainterBricks``
      - Bricks taken from painters smaller on screen than one that needed room.
    * - ``PaletteMerges``
      - Stains that shared the entry of their type in a brick whose palette was full.
    * - ``PaletteEvictions``
      - A brick's soonest-expiring stain lost to a new type, as its palette was full.

These are what the pool held at the end of its last update:

.. list-table::
    :header-rows: 1
    :widths: 30 70

    * - Name
      - Meaning
    * - ``Painters``
      - Painters.
    * - ``StainBricks``, ``Nodes``
      - The units in use as bricks and as nodes.
    * - ``TableWords``
      - Words of the table region in use.
    * - ``Strokes``, ``StrokesWaiting``
      - Strokes kept, and those not yet painted into bricks.
    * - ``StrokesWaitingForRoom``
      - Strokes of painters that found no room in that update.
    * - ``Impacts``
      - Impacts drawn.
    * - ``BufferBytes``
      - Size of the buffer; 0 while it doesn't exist.

How it works
------------

This section is for engine programmers. The layouts are documented in ``Tr2PainterLayout`` in
``trinity/Painter/Tr2PainterPool.h`` and ``.cpp``, which ``Painter.fxh`` and ``Painter.fx`` repeat.

- **Strokes are the truth, bricks a cache.** A painter keeps each stain as a 32-byte stroke until it expires. Bricks
  can be dropped at any time (a level change, a hidden painter, another painter taking them, a lost device) and the
  strokes are painted into new ones.
- **The mesh entry.** ``PerObjectPS.PainterIndex`` is where the mesh's entry is in the table region. It holds the
  transform from the mesh's space to the painter's grid, always the identity as the grid is in the mesh's space, and
  where the painter's header starts.
- **The sparse tree.** A painter's header and top-level table sit in the table region. Below the table come ``depth``
  levels of nodes of 4^3 entries; level 0 nodes are pages, whose entries point at the slots of 4^3 bricks. A brick is
  8^3 texels and shares its faces with its neighbours, so brick ``b`` covers texels ``7b`` to ``7b + 7``. Only nodes on
  the way to painted bricks exist. Larger bounds get more levels, keeping the top-level table within 512 entries.
- **The brick layout.** A brick's slot is a palette of 4 16-bit entries, of which entries 1 to 3 hold a stain (a type
  and the step it expires at) and index 0 means none. Then come 64 words, one per x-row of 8 texels, each texel a 2-bit
  palette index and a 2-bit distance to the stain's edge. The distances put the edge between texels.
- **The stain clock.** Stains expire on a clock of 256 steps of ``maxStainTime / 120`` each, which wraps. A stain
  lasts at most 120 steps, under half the clock, so expiry steps compare correctly across the wrap. The CPU empties a
  palette entry, and frees a slot once all its stain has expired, at the step the GPU stops drawing it.
- **The Splat pass.** Each frame the CPU works out which bricks the new strokes reach, gives them slots and palette
  entries, and uploads the changed palettes and nodes. ``Painter.fx`` (technique ``Splat``) then runs one thread group
  per brick and one thread per x-row, writing each texel's index and distance.
- **Impacts** don't go into bricks. Each frame the pool uploads the impacts of shown painters, each followed by an 8^3
  cell grid over its bounds, and the shaders draw them exactly.

Known limits
------------

- Painting the strokes again after a level change is spread over frames (at most 4096 strokes a frame). When many
  objects change level at once, the new bricks can show as a brief pop.
- Only shown painters hold room. A painter that comes into view paints its strokes again before its stains show.
- Paint moves rigidly with its mesh: it doesn't follow bones or morph targets.
- Impacts merge only along collinear segments of the same brush; a beam that sweeps a curve keeps more impacts.
