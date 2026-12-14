Voxel Support
=============

Trinity provides limited voxel support for rendering and manipulating voxel-based geometry within the engine.
The support contains the data layer (``Tr2VoxelData``) for storing voxel information and its views: ``Tr2VoxelGeometry``,
``Tr2VoxelTexture``, and ``Tr2SdfVoxelTexture``.

The data layer is responsible for storing and manipulating voxel data, while views process that data for rendering.

Defining data using voxels and building meshes based on that data is both memory and computationally expensive, especially for high-resolution voxel grids. 
Careful consideration of the voxel grid dimensions and data channel types is important to balance memory usage and performance.
Features described here were implemented with an assumption of fairly small voxel grids (up to 64<sup>3</sup>). They will
work at larger sizes, but performance and memory usage may become a real concern.


Data
----

Voxel data for various views is specified using the ``Tr2VoxelData`` class. This class is simply a storage container
for 3D voxel grids. The class allows specifying multiple data points for each voxel. Internally, the data is stored
in tightly packed 3D arrays, optionally with some compression.

When constructing the object of type ``Tr2VoxelData``, you provide the dimensions of the voxel grid and a description of 
data "channels" that will be stored for each voxel. The channel description consists of:

- Element type (e.g., float, int)
- Number of elements (e.g., 1 for scalar, 3 for vector): 1 to 4
- Is the channel data normalized (boolean)

Element type specifies how the data is stored internally, such as float or integer, and affects precision and memory layout.
Possible element types are specified in ``trinity.Tr2VoxelDataType`` enum:

+-----------------------------------+-----------------------------+-------------------+
| Element Type                      | Description                 | Bytes per element |
+===================================+=============================+===================+
| ``Tr2VoxelDataType.Boolean``      | Boolean data                | 1 bit             |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.Float``        | 32-bit floating point       | 4                 |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.Float16``      | 16-bit floating point       | 2                 |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.UInt8``        | 8-bit unsigned integer      | 1                 |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.UInt16``       | 16-bit unsigned integer     | 2                 |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.UInt32``       | 32-bit unsigned integer     | 4                 |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.Int8``         | 8-bit signed integer        | 1                 |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.Int16``        | 16-bit signed integer       | 2                 |
+-----------------------------------+-----------------------------+-------------------+
| ``Tr2VoxelDataType.Int32``        | 32-bit signed integer       | 4                 |
+-----------------------------------+-----------------------------+-------------------+

When the "normalized" flag is set, the Python interface to the data (``SetVoxels``, ``SetAllVoxels``, ``GetPayloadData``) would
represent values as normalized floats in the range [0, 1] for unsigned types and [-1, 1] for signed types, but the underlying storage 
remains integer. Only Int8, UInt8, Int16 and UInt16 types can be normalized.

For example, constructing the data with a couple of channels would look like:

.. code-block:: python

    data = trinity.Tr2VoxelData(
        (16, 16, 16),  # Dimensions of the voxel grid
        (  # Channels for each voxel
            {"type": trinity.Tr2VoxelDataType.Float, "elements": 3, "normalized": False},
            {"type": trinity.Tr2VoxelDataType.UInt8, "elements": 1, "normalized": True}
        )
    )



Modifying data
^^^^^^^^^^^^^^

When the data is constructed, all channels are initialized to zero. There are a couple of ways to set the values for individual voxels.

The method ``SetAllVoxels(channels : Sequence[int], voxel_data : Iterable[Tuple])`` can be used to initialize data channels for all voxels. 
The ``channels`` parameter is a list of channel indices that you want to set, and ``voxel_data`` is a sequence of tuples containing the values for each voxel in the specified channels.

The order of the elements in ``voxel_data`` is row-major order, meaning that the first element corresponds to the voxel at coordinates (0, 0, 0), the second element corresponds to (1, 0, 0), and so on.

For example, to set all voxels in the first channel to ``(1.0, 0.0, 0.0)`` and all voxels in the second channel to ``255``, you could do:

.. code-block:: python

    data.SetAllVoxels(
        channels=[0, 1],
        voxel_data=[((1.0, 0.0, 0.0), 255)] * (16 * 16 * 16)
    )


Note, that the ``voxel_data`` is an iterable sequence, so it is possible to use generators or other iterable constructs to generate the voxel data dynamically. For example,

.. code-block:: python

    voxel_data_generator = (((1.0, 0.0, 0.0), x % 256) for x in range(16 * 16 * 16))
    data.SetAllVoxels(
        channels=[0, 1],
        voxel_data=voxel_data_generator
    )

Also, note that ``voxel_data`` is always a sequence of tuples, so when resetting a single channel, you still need to provide a tuple, for example:

.. code-block:: python
    data.SetAllVoxels(
        channels=[1],
        voxel_data=[(255,)] * (16 * 16 * 16)
    )

As described before, when a channel is normalized, the interface values are expected to be floating-point numbers in the normalized range. For example:

.. code-block:: python
    data = trinity.Tr2VoxelData(
        (16, 16, 16),
        (
            {"type": trinity.Tr2VoxelDataType.UInt8, "elements": 1, "normalized": True}
        )
    )
    data.SetAllVoxels(
        channels=[0],
        voxel_data=[(0.5,)] * (16 * 16 * 16)  # Normalized value for the first channel
    )

The second method for setting voxel data is useful for sparse updates. The method ``SetVoxels(channels : Sequence[int], voxel_data : Iterable[Tuple])`` has a 
similar interface to ``SetAllVoxels``, but it expects the first element of per-voxel tuples to contain the voxel coordinates ``(x, y, z)``, followed by the values for each channel.

For example, to set the voxel at coordinates ``(0, 0, 0)`` with values ``(1.0, 0.0, 0.0)`` for the first channel and ``255`` for the second channel, you could do:

.. code-block:: python

    data.SetVoxels(
        channels=[0, 1],
        voxel_data=[((0, 0, 0), (1.0, 0.0, 0.0), 255)]
    )

If the data contains any views attached to it, these views will be automatically updated to reflect the changes made through ``SetVoxels`` or ``SetAllVoxels``.
Since view updates can be quite expensive, it is recommended to batch voxel updates whenever possible to minimize the performance impact.

Another, very usage-specific way to set voxel data is to use the ``PopulateSdf(occupancyData : Tr2VoxelData, occupancyChannelIndex : int, sdfChannelIndex : int, getSdf : Callable[[int, int, int], float])`` method.
This method is used to populate a signed distance function (SDF) channel based on occupancy data (primarily to be used by ``Tr2VoxelGeometry``). The reason for this 
method is that SDF function may be expensive to compute, and this method tries to limit SDF function invocations. The method looks at the occupancy data of the neighboring voxels and only invokes the ``getSdf`` 
callable for voxels that are on the boundary between occupied and empty voxels. For interior voxels, it sets the SDF value to either -1.0 or 1.0 for occupied and empty voxels, respectively.
The argument ``occupancyData`` is a ``Tr2VoxelData`` instance containing occupancy data (which can be the same as the voxel data being updated), and ``occupancyChannelIndex`` is the index of the 
channel in that data that contains occupancy information. The argument ``sdfChannelIndex`` is the index of the channel in the current voxel data that will be populated with SDF values. 
There are restrictions on the types of occupancy and SDF channels: see `Meshes from voxel data`_ section for details.
The argument ``getSdf`` is a callable that takes voxel coordinates (x, y, z) and returns the SDF value for that voxel.
Note that if ``getSdf`` raises an exception, the method will stop processing and propagate the exception. The SDF values for voxels that were processed before the exception was raised will be set, 
but the rest of the voxels will remain unchanged, and no listeners will be notified.

It is also possible to pause view updates temporarily while performing multiple voxel updates to further improve performance. The ``Tr2VoxelData`` class provides methods
``PauseNotifications()`` and ``ResumeNotifications()`` to control the view update behavior explicitly.

For querying the voxel data, the ``Tr2VoxelData`` class has ``GetPayloadData(channel : int, coords : Tuple[int, int, int])`` to retrieve the value of a specific channel for a voxel. 

Persistence
^^^^^^^^^^^

It is possible to persist ``Tr2VoxelData`` instances to .red files along with the data stored in them. The internal representation of ``Tr2VoxelData`` is stored as binary
blobs in .red files. Because of that, the files (or rather the voxel data) are not human-readable or easily mergeable. Persistence is therefore mainly intended for 
debugging or short-term storage rather than for storing in source control.


Meshes from voxel data
----------------------

The class ``Tr2VoxelGeometry`` is a procedural geometry provider that builds mesh representations from voxel data provided by ``Tr2VoxelData`` instances. Procedural geometry 
can then be used with procedural meshes for rendering. The per-voxel data it uses is either a occupancy or a signed distance function (SDF) stored per-voxel, or it can use both.

The occupancy data is expected to be a single channel Boolean or a denormalized integer value indicating whether a voxel is occupied or empty. For integers, values equal to zero
are considered empty, while non-zero values are considered occupied.

The signed distance function (SDF) data is expected to be a single channel floating-point value or a normalized Int8 value representing the distance from the voxel center to 
the nearest surface. Positive values indicate that the voxel is outside the surface, while negative values indicate that it is inside. The SDF function is expected to be sampled
at the voxel centers. The source SDF is gently blurred before being used to generate the mesh. It helps to reduce aliasing artifacts because of the discrete nature of the voxel grid.

The geometry can combine occupancy and SDF data as an intersection of both criteria. This is useful for "carving out" individual voxels for a shape defined with an SDF.

The output mesh vertex positions are in "grid space" - meaning that each voxel has a size of 1.0 in all dimensions, but shifted so that the center of the grid is at the origin. 
For example, a mesh generated from a 15x15x15 voxel grid would have its bounds from (-7.5, -7.5, -7.5) to (7.5, 7.5, 7.5).

Building a mesh out of voxel data may take time, especially for large voxel grids. The build happens on a worker thread, so the main thread remains responsive during the mesh 
generation process. Nevertheless, the build time would be perceived as latency, so it is important to be aware of the potential performance impact when working with large voxel 
grids and complex mesh generation methods.


Defining the data
^^^^^^^^^^^^^^^^^

The attributes of ``Tr2VoxelGeometry`` for dealing with voxel data are:

``voxelData``
  Instance of ``Tr2VoxelData`` containing the voxel data.

``shapeChannelIndex``
  Index of the channel containing the signed distance function (SDF) data, also referred to as the shape channel. Defaults to ``-1`` - meaning no shape channel is set.

``shapeTransformScale``
  Scale factor applied to the shape channel. It is useful for normalized SDF values to convert them to the appropriate scale. Defaults to ``1.0``.

``shapeTransformOffset``
  Offset applied to the shape channel. It is useful for normalized SDF values to convert them to the appropriate scale. Defaults to ``0.0``.

``occupancyChannelIndex``
  Index of the channel containing the occupancy data. Defaults to ``-1`` - meaning no occupancy channel is set.

``dataTagChannelIndex``
  Index of the channel containing the data tag. Defaults to ``-1`` - meaning no data tag channel is set.

Data tags are arbitrary per-voxel data that ``Tr2VoxelGeometry`` injects into vertex data. Since the mesh is defined on borders between solid and empty voxels, the mesh
will contain two data tags per vertex: one for the solid and one for the empty voxel.

Data type restrictions for channels:

+------------------+---------------------------------------+
| Channel          | Data Type                             |
+==================+=======================================+
| Shape (SDF)      | 1 element Float32 or normalized UInt8 |
+------------------+---------------------------------------+
| Occupancy        | 1 element Boolean                     |
+------------------+---------------------------------------+
| Data Tag         | 1 element Boolean or Int8             |
+------------------+---------------------------------------+


Mesh generation
^^^^^^^^^^^^^^^

The ``Tr2VoxelGeometry`` has several methods for generating the mesh. The attribute ``method`` specifies the algorithm used for mesh generation. Possible values are:

``trinity.Tr2VoxelGeometryMethod.Simple``
  Simple method that generates cubes for occupied voxels. This method is meant for quick visualization and debugging purposes. This method does not support the
  majority of the mesh generation features provided by the other methods.

``trinity.Tr2VoxelGeometryMethod.SurfaceNets``
  Method that generates a mesh using the `surface nets`_ algorithm. This method produces a smooth surface. 

``trinity.Tr2VoxelGeometryMethod.DualContouring``
  Method that generates a mesh using the `dual contouring`_ algorithm. It is similar to the surface nets method 
  but it is able to produce hard edges where necessary. On the other hand, it is somewhat slower.

.. _surface nets: https://en.wikipedia.org/wiki/Isosurface#Surface_nets
.. _dual contouring: https://en.wikipedia.org/wiki/Isosurface#Dual_contouring

The mesh can be subdivided into polygons smaller than one voxel by adjusting the ``subdivision`` attribute of ``Tr2VoxelGeometry``. This allows for finer detail in the generated mesh.
Subdivision is specified as an integer value, where ``1`` means no subdivision (one polygon per voxel face), ``2`` means each voxel face is subdivided into four smaller polygons, and so on.
The subdivided polygon vertices are fit to the underlying voxel shape. Subdivision, along with the voxel grid resolution, is the biggest factor in build performance and memory consumption.

A cheaper alternative to ``subdivision`` is tessellation. Like subdivision, tessellation increases the number of polygons used to represent the voxel surface, but it does not follow 
the voxel surface. Tessellated vertices stay flat on the original polygon. The reason to use tessellation is to increase the polygon density when the shader used for rendering the
mesh performs high-frequency vertex displacement. Tessellation level is controlled with the ``tessellation`` attribute of ``Tr2VoxelGeometry``. Note that it is exponential in nature, 
meaning that each increment in the tessellation level significantly increases the number of polygons. Tessellation is applied as the last step in the mesh generation process, 
after subdivision and other modifications have been made. Generally, tessellation is less expensive than subdivision in terms of build performance.

After the class creates an initial mesh, it can apply relaxation passes to the mesh to smooth out irregularities. The attribute ``relaxIterations`` controls the number of relaxation passes applied. 
Higher values result in a smoother mesh.

Mesh (re)generation is triggered whenever the voxel data or any of the attributes of ``Tr2VoxelGeometry`` are modified. It is possible to pause mesh generation by using the methods ``LockBuild`` and ``UnlockBuild``.
For example:

.. code-block:: python

    voxel_geometry = trinity.Tr2VoxelGeometry()
    voxel_geometry.LockBuild()
    try:
        voxel_geometry.voxelData = data
        voxel_geometry.shapeChannelIndex = 2
    finally:
        voxel_geometry.UnlockBuild()

Surface cuts
^^^^^^^^^^^^

Surface cuts are procedural modifications applied to the mesh after it has been generated. They are somewhat domain-specific, mostly tailored towards asteroid/terrain surfaces.
Surface cuts are only applied to interior vertices of the mesh, not the ones that define the silhouette.

Attributes that control surface cut features are:

``cutSeed``
    Random seed used for generating surface cuts. Changing this value will result in different cut patterns. Regenerating a mesh with the same cut seed will produce the same pattern.

``facetSpacing``
    Distance between facets in grid units (i.e., 1 - is one voxel size).

``facetDepth``
    How far below the surface facet planes sink, in grid units; 0 disables facets.

``facetMaxCut``
    Deepest cut a facet makes, in cell units.

``cleaveDepth``
    Depth of cleaving cuts, in grid units; 0 disables cleaving.

LODs
^^^^

The output of the voxel geometry class is the generated mesh with possibly multiple LODs.
LODs for the mesh are constructed by first reducing tessellation level, then by reducing subdivision, and finally by downsampling the voxel data. The maximum number of LODs
is determined by the ``lodLevels`` attribute of the ``Tr2VoxelGeometry`` class.

It is recommended to have at least a few LODs to ensure good GPU performance.

LODs created by reducing tessellation and subdivision levels look similar to the original mesh but with progressively lower detail. But the ones created by downsampling the 
voxel data may exhibit more noticeable changes in the overall shape of the mesh. It may make sense to limit the number of LODs created through downsampling to avoid 
significant deviations from the original mesh.

Vertex attributes
^^^^^^^^^^^^^^^^^

The mesh generated by ``Tr2VoxelGeometry`` will contain the following vertex attributes:

- Vertex position in local space (HLSL declaration: ``float3 position : POSITION0``)
- Vertex smooth normal in local space (HLSL declaration: ``float3 smoothNormal : NORMAL0``). This one can be used for vertex displacement.
- Vertex split normal in local space (HLSL declaration: ``float3 splitNormal : NORMAL1``). This one can be used for shading. These normals are split if the angle between adjacent 
  faces exceeds a certain threshold.
- Extra data (HLSL declaration: ``float4 extraData : TEXCOORD0``). This attribute contains signed curvature in X component, smoothed signed curvature in Y component, a data tag for 
  the solid cell in Z component, and a data tag for the empty cell in W component.

Except for the vertex position, all other attributes are optional. To specify which attributes should be included, you can change the ``components`` attribute of the ``Tr2VoxelGeometry`` class. 
It is a bitfield where each bit corresponds to a specific vertex attribute. By setting or clearing the appropriate bits, you can control which attributes are generated and included in the mesh. 
Bitfield constants are defined in ``trinity.Tr2VoxelGeometryComponents``. For example:

.. code-block:: python

    voxelGeometry = trinity.Tr2VoxelGeometry()
    voxelGeometry.components = trinity.Tr2VoxelGeometryComponents.SmoothNormals | trinity.Tr2VoxelGeometryComponents.Curvature

would result in the following vertex attributes being included in the generated mesh:

.. code-block:: hlsl

    struct VertexInput
    {
        float3 position : POSITION0;
        float3 smoothNormal : NORMAL0;
        float4 extraData : TEXCOORD0; // only x component (signed curvature) is used
    };


It is possible to generate packed tangents instead of normals in the output mesh. Packed tangents are only provided for compatibility with other shaders as the ``Tr2VoxelGeometry`` class 
does not actually generate tangent vectors, so only the normal in the packed tangent is meaningful. To turn on packed tangents, set ``packedTangents`` attribute to ``True``. In this case, 
normal vectors in the vertex attribute would be ``float4 smoothTangents : TANGENT0`` and ``float4 splitTangents : TANGENT1``. Using packed tangent does not change memory requirements for the 
mesh, but increases build time slightly.

HLSL declarations for vertex inputs can be found in the Carbon/Tr2VoxelGeometry.fxh file.

Textures from voxel data
------------------------

The class ``Tr2VoxelTexture`` allows creating GPU textures from voxel data. These textures can then be used like any other texture objects (``TriTextureRes`` or ``Tr2RenderTarget``) with 
materials. Voxel textures take a single data channel from voxel data and upload it to the GPU as a texture. To create a voxel texture, you need to provide a ``Tr2VoxelData`` object and 
the channel index: ``trinity.Tr2VoxelTexture(data : trinity.Tr2VoxelData, channel : int)``. Both arguments are optional (channel defaults to 0 if not specified).

The class chooses the pixel format for the texture based on the type of voxel data and the selected channel. Most of the time there is a direct match between the two, but 3-component channel
data is not supported. For Boolean types, the texture format will be ``R8_UINT``, 'R8G8_UINT' for 2-channel data, and ``R8G8B8A8_UINT`` for 4-channel data.

It is also possible to change the data or channel after the texture has been created by setting the ``voxelData`` and ``channel`` attributes of the ``Tr2VoxelTexture`` instance.

The texture gets updated automatically whenever the voxel data or channel changes. This ensures that the GPU texture always reflects the current state of the voxel data.

Signed distance field textures
------------------------------

The class ``Tr2SdfVoxelTexture`` allows creating signed distance field (SDF) textures from voxel data. The SDF it creates matches the one for ``Tr2VoxelGeometry``. See `Meshes from voxel data`_
for details on how the SDF is generated and used in mesh creation.

The constructor of ``Tr2SdfVoxelTexture`` has a signature: ``trinity.Tr2SdfVoxelTexture(data : trinity.Tr2VoxelData=None, shapeChannel : int=-1, shapeScale : float=1.0, shapeOffset : float=0.0, occupancyChannel : int=-1)``. 
All arguments are optional and can be modified after the texture has been created by setting the corresponding attributes of the ``Tr2SdfVoxelTexture`` instance: ``shapeChannelIndex``, 
``shapeTransformScale``, ``shapeTransformOffset``, and ``occupancyChannelIndex``.

The pixel format of the resulting GPU texture is controlled with the ``storageFormat`` attribute of the ``Tr2SdfVoxelTexture`` instance. It can be one of the following:

- ``trinity.Tr2SdfVoxelTextureStorageFormat.Int8Norm``: normalized 8-bit signed integer format.
- ``trinity.Tr2SdfVoxelTextureStorageFormat.Int16Norm``: normalized 16-bit signed integer format.
- ``trinity.Tr2SdfVoxelTextureStorageFormat.Float16``: 16-bit floating point format.
- ``trinity.Tr2SdfVoxelTextureStorageFormat.Float32``: 32-bit floating point format.

In any case, the pixel format will contain one red channel.

The class allows applying a linear transformation for the SDF values before they are stored in the pixel data, which is important for normalized formats. This transformation is controlled 
by the ``outputTransformScale`` and ``outputTransformOffset`` attributes, which correspond to the scale and offset applied to the SDF values.

Although constructing an SDF is relatively cheap, the class uses a worker thread for construction, so updates to the texture will have some latency.
