// Classification config: maps a source file (and, where a file is shared, an individual class) to a subsystem id.
// Used by audit.js and regen-more.js. See UPDATING.md.
//
// Most subsystems map straight from a directory. Two zones hold classes for SEVERAL subsystems and are resolved
// per-file/per-class via overrides.json:
//   - trinity/Eve/**            -> Eve-Objects / Eve-Children / Eve-Support
//   - flat trinity/*.h|.cpp and trinity/Include/**  -> Core-Math / Core-Render / Core-Geometry / Core-Animation (+ a
//     few Curves/Shader/Interior/Sprite2d interfaces that live in Include)
// overrides.json is generated from the curated data (see UPDATING.md "Refreshing the classifier"); edit it (or add a
// classOverride below) when the audit reports an unclassifiable file in a shared zone.
'use strict';
const overrides = require('./overrides.json');   // { fileOverrides: {fileBase -> subsystem}, classOverrides: {class -> subsystem} }

module.exports = {
  // directory → subsystem (first matching prefix wins). trinity/<X> where the dir name IS the subsystem id.
  dirRules: [
    { prefix: 'trinityal/', subsystem: 'trinityal' },
    { prefix: 'shadercompiler/', subsystem: 'ShaderCompiler' },   // offline effect compiler (tests/ already excluded by trackedSources)
    ...['Curves','Controllers','Particle','Resources','PostProcess','Sprite2d','Shader','UI',
        'Utilities','Interior','Lights','Font','Wod','Raytracing','Audio','RenderJob']
        .map(d => ({ prefix: 'trinity/' + d + '/', subsystem: d })),
  ],
  fileOverrides: overrides.fileOverrides,     // shared-zone files → subsystem
  classOverrides: overrides.classOverrides,   // individual classes that override their file's subsystem
  // Shared-zone files (by basename) that declare no curated type, so gen-overrides cannot derive their subsystem from the
  // data; it merges these in (a curated assignment wins). Maintain by hand.
  pinnedFiles: {
    TriDevice11: 'Core-Render', TriDevice12: 'Core-Render', TriDeviceMetal: 'Core-Render', TriDeviceStub: 'Core-Render',
    ALResultBlue: 'Core-Render', ContinueOnMainThread: 'Core-Render', TriConstants: 'Core-Render', Tr2FFXDenoiser: 'Core-Render',
    Tr2ImageIOHelpers: 'Resources', Tr2VertexDefinitionUtilities: 'Core-Geometry', TbbStub: 'Utilities',
    EveChildModifierTransformCommon: 'Eve-Children', TriPythonThunkers: 'Core-Render', Tr2LabelTextParser: 'UI', EveSOFData_Blue2: 'Eve-Objects',
    // headers with no includers at v8.0.0 (dead), pinned so the audit stops listing them
    Point: 'Core-Math', ITr2GeometryProvider: 'Core-Geometry', ITr2AudioEmitter: 'Audio',
  },
  // generator macros that DEFINE a type as their first argument, e.g. SOCKET_PARAM_DECLARE(EveSocketParameterBool, bool)
  defMacros: ['SOCKET_PARAM_DECLARE', 'SOF_PARAM_DECLARE'],
  // subsystems present in the explorer but NOT backed by scannable trinity source (external framework / curated-only)
  externalSubsystems: ['Blue'],
  // Known types referenced by the data that live OUTSIDE tracked trinity source (vcpkg math, Blue framework, shader-only,
  // nested `::` types). The audit treats these as expected; anything ELSE the data references that no longer resolves is
  // flagged as a rename/removal. Maintain by hand: if the audit flags a name as removed but it's genuinely external
  // (a new vcpkg/Blue type), add it here; if a listed type comes into tracked source, drop it.
  externalTypes: [
    'AxisAlignedBoundingBox','Be::Result<HRESULT>','BlueAsyncRes','ICurveSetDriver','IStretchAudio','Tr2BitmapDimensions','CcpParser::Program','Color',
    'IBlueEvents','IBluePlacementObserver','ICacheable','ICustomPersist','IInitialize','IListNotify','INotify',
    'IRoot','IBlueResource','ISimTimeRebaseNotify','ITr2BoxVolume','ITr2AudEmitter','ITr2Audio','ITriColorFunction','ITriCurveLength','ITriFunction',
    'ITriObserverLocal','ITriQuaternionFunction','ITriScalarFunction','ITriVectorFunction','Matrix','Plane',
    'PriorityBlend::Attribute','Quaternion','Vector3','cmf::AnimationSequencer',
  ],
};
