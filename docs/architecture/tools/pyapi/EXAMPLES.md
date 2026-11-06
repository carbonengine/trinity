# Writing examples for the Python API page

The page `docs/architecture/trinity-python-api.html` shows, per class, method, module function and package helper, a
short worked example in the style of Unity's script reference. The examples live in `examples/<Subsystem>.json` next to
this file and are merged by `scan-pyapi.js --write`; `validate-examples.js` checks them (see UPDATING.md). This is the
standard they follow and the way to add or change one.

## What every example must be
1. **Valid Python 3 without f-strings** (the checker compiles with the local python, which may be 2.7): `print(x)`,
   `'%s' % x`; no type annotations. 2–12 lines. Starts with the imports it needs.
2. **Does one meaningful thing** and makes the effect visible: a `print(...)` of a result, an object added to the scene,
   an attribute whose change the reader can see. Not a bare call with default values.
3. **Uses real context** rather than empty freshly made objects wherever the API acts on a scene, device or window:
   - the current scene: `scene = sceneutils.FindScene()` (`import trinutils.sceneutils as sceneutils`; client and
     Graphite console; it returns `trinity.device.scene` or the scene of the running render job);
     `sceneutils.GetOrCreateScene()` when the example needs a scene of its own.
   - the device `trinity.device`, the main window `trinity.mainWindow` (`x, y = trinity.mainWindow.GetCursorPos()`),
     `trinity.adapters`, `trinity.platformInfo`, `trinity.settings`, `trinity.fontMan`, `trinity.textureAtlasMan`,
     `trinity.renderJobs`, `trinity.graphs` — never construct the classes behind these.
   - the camera in the client: `camera = sm.GetService('sceneManager').GetActiveCamera()` with
     `camera.projectionMatrix`, `camera.viewMatrix`, `trinity.device.viewport` (in the Graphite console: the render
     job's `EveSpaceSceneRenderDriver` `.projection` / `.view`).
   - render jobs: `job = trinity.CreateRenderJob('name')`, steps through `job.steps.append(trinity.TriStepX(...))`,
     scheduled with `trinity.renderJobs.recurring.append(job)` (what `job.ScheduleRecurring()` does).
   - a ship from DNA: `sof = trinity.EveSOF()`,
     `sof.dataMgr.SetData(blue.resMan.LoadObject('res:/dx9/model/spaceobjectfactory/data.red'))`,
     `ship = sof.BuildFromDNA('data_cr_heavy_01:dataist_generic:dataist')` (a hull that exists in the local SOF data),
     `scene.objects.append(ship)`. A ship's effect children are `ship.effectChildren`.
   - a saved object: `trinity.Load('res:/path/to/file.red')`; waiting: `blue.synchro.Yield()` in a loop or
     `trinity.WaitForResourceLoads()`.
   - enum values: `trinity.<Enum>.<VALUE>` with the Python names (the chooser labels, e.g.
     `trinity.BUFFER_USAGE_FLAGS.CPU_WRITE`, not the C++ enumerator); a label that is not an identifier is reached with
     `getattr(trinity.TaaDebug, 'Motion Vectors')`. Exception: the 13 enums registered with plain `BLUE_REGISTER_ENUM`
     put their values straight on the module and have no enum object — write `trinity.RJ_DONE`,
     `trinity.TRIPASS_MAIN_RENDER`, `trinity.TR2_SBM_BLEND`, never `trinity.RENDERJOB_STATUS.RJ_DONE`. The page's enum
     list says which are which; the validator rejects the wrong form.
   - write for Frontier, the base game. Use only the ship, turret and resources `examples/_games.json` knows how to swap
     for EVE (or add the swap there), so the EVE view stays runnable; the scanner flags what still does not hold in EVE.
   - vectors are tuples `(x, y, z)`, quaternions / colours `(x, y, z, w)`, matrices 4×4 nested tuples.
4. **Only names that exist**; a method's arguments follow its signature (optional ones may be omitted). Abstract and
   interface classes are never constructed: use a concrete class that chains to them or obtain the object from a real
   one. A mapped `__init__` is shown as construction, `obj = trinity.X(a, b)`, never as `obj.__init__(...)`.
5. **One idea per example**; a `# change: …` comment marks the line the reader is meant to edit. No placeholders.
   If no meaningful example can be written, set `"example": null` with a one-line `"why"`; the page then shows the
   generated call shape, labelled as such.
6. The "N uses in M files" references on the page are a separate section; they never stand in for the example.
7. **More than one example only when each has its own reader.** An entry's `example` (or a class's `usage`) may be a
   list of `{"title", "code"}` instead of one string, and the page shows one titled block per item. Use it when the same
   call is set up differently in the client and in the Graphite console (the picking calls on `EveSpaceScene`: the
   client camera comes from `sm.GetService('sceneManager').GetActiveCamera()` and the cursor from `trinity.mainWindow`;
   Graphite has no `sm`, its camera lives in the Trinity Panel's job, `trinity.renderJobs.FindByName('TrinityRenderWindow')`,
   whose `renderDriver.projection` / `.view` hold the live matrices and whose swap chain gives the viewport size), or
   when a constructor's documented overloads do different things (`Tr2HostBitmap(texture)` copies pixels,
   `Tr2HostBitmap(w, h, mips, format)` makes an empty bitmap; `TriTextureRes(renderTarget)` wraps a target for sampling).
   Do not add a second example to show another value of the same argument: that is what the `# change:` comment is for.

## File format (`examples/<Subsystem>.json`)
```json
{ "sub": "<Subsystem>",
  "classes": [ { "name": "EveSpaceScene", "usage": "…python…",
      "methods": [ { "name": "PickObject", "example": [ { "title": "In the client, under the cursor", "code": "…python…" },
                                                      { "title": "In the Graphite console, at the panel centre", "code": "…python…" } ] },
                   { "name": "PickInfinity", "example": "…python…", "why": null } ],
      "attributes": [ { "name": "display", "example": "…python…" } ] } ],
  "functions": [ { "name": "…", "example": "…" } ],   "helpers": [ { "name": "…", "example": "…" } ] }
```
`usage` is the class-level example (how to get an instance and do something small). `attributes` are optional and only
for attributes whose read / write deserves more than the generic two-liner. The first set (v8.0.0, 2026-11-06) was
written per subsystem from the API data plus real Frontier call sites, checked by the validator, and not run in a client.
