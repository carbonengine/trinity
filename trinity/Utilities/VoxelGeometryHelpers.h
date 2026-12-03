// Copyright © 2026 CCP ehf.

#pragma once

#include "../Tr2SignedDistanceField.h"

/**
 * @brief Helper class for vertex neighbor information. Contains per-vertex spans of neighbors.
 */
template <typename T>
class VertexNeighbors
{
public:
	struct Span
	{
		const T* begin() const
		{
			return first;
		}
		const T* end() const
		{
			return last;
		}
		size_t size() const
		{
			return size_t( last - first );
		}
		bool empty() const
		{
			return first == last;
		}
		const T& operator[]( size_t i ) const
		{
			return first[i];
		}

		const T* first;
		const T* last;
	};
	Span operator[]( size_t vertex ) const
	{
		const auto* data = m_neighbors.data();
		return { data + m_offsets[vertex], data + m_offsets[vertex + 1] };
	}
	/// @brief The number of vertices.
	size_t size() const
	{
		return m_offsets.empty() ? 0 : m_offsets.size() - 1;
	}

protected:
	/// @brief The offsets into the neighbors array for each vertex.
	std::vector<uint32_t> m_offsets;
	/// @brief Indices of the neighbouring vertices, groupped per vertex.
	std::vector<T> m_neighbors;
};

/**
 * @brief Per-vertex polygon-perimeter adjacency in compressed form: the neighbours of vertex v are
 * neighbors[offsets[v]..offsets[v + 1]), unique and sorted ascending.
 */
struct PolygonNeighbors : public VertexNeighbors<uint32_t>
{
	PolygonNeighbors() = default;

	/**
	 * @brief Initializes a PolygonNeighbors object using polygon vertex index data.
	 * @param vertexCount The total number of vertices in the mesh.
	 * @param polygonVertexCount The number of vertices per polygon.
	 * @param polygons A flat array of vertex indices defining all polygons.
	 */
	PolygonNeighbors( size_t vertexCount, size_t polygonVertexCount, const std::vector<uint32_t>& polygons );
};

/**
 * @brief Per-vertex polygon corners in compressed form: the corners of vertex v, as indices into the polygon index array, in
 * ascending order. A corner c belongs to polygon c / polygonVertexCount.
 */
struct VertexCorners : public VertexNeighbors<uint32_t>
{
	/**
	 * @param vertexCount The total number of vertices in the mesh.
	 * @param polygons A flat array of vertex indices defining all polygons.
	 */
	VertexCorners( size_t vertexCount, const std::vector<uint32_t>& polygons );
};


/**
 * @brief Splits each quad along the diagonal whose two triangles are closer to coplanar.
 * @param positions The positions of the vertices.
 * @param quads The vertex indices of the quads.
 * @return A vector of triangle indices.
 */
std::vector<uint32_t> Triangulate( const std::vector<Vector3>& positions, const std::vector<uint32_t>& quads );

/**
 * @brief Computes the cosine of the angle between the normals of a quad's two triangles.
 * @param n0 The normal vector of the first triangle.
 * @param n1 The normal vector of the second triangle.
 * @return The cosine of the angle between the two normals, or -2 if either normal is degenerate.
 */
float GetFoldCosine( const Vector3& n0, const Vector3& n1 );

/**
 * @brief Computes the normal of a triangle defined by three points.
 * @param p0 The first vertex of the triangle.
 * @param p1 The second vertex of the triangle.
 * @param p2 The third vertex of the triangle.
 * @return The normal vector of the triangle. The vector is not normalized and its length is twice the area of the triangle.
 */
Vector3 GetTriangleNormal( const Vector3& p0, const Vector3& p1, const Vector3& p2 );

/**
 * @brief Computes area-weighted vertex normals.
 * @param positions The positions of the vertices.
 * @param indices Vertex indices for triangles.
 * @return A vector of vertex normals (same size as positions).
 */
std::vector<Vector3> ComputeNormals( const std::vector<Vector3>& positions, const std::vector<uint32_t>& indices );


/**
 * @brief Result type of the SplitNormals function, containing the new normals and a remapping of original vertex indices to new vertex indices.
 */
struct SplitNormalInfo
{
	/// @brief The new normals after splitting. Normals will always get populated, even if no splitting occurs.
	std::vector<Vector3> normals;
	/// @brief Triangle vertex indices.
	std::vector<uint32_t> indices;
	/// @brief A remapping of new vertex indices to original (pre-split) vertex indices. If empty, the input attributes and indices are unchanged (i.e. no splitting occurred).
	std::vector<uint32_t> remapping;
};

/**
 * @brief Splits triangle normals over hard edges. The triangles around a vertex fall into fans, joined across the edges they share
 * where the two fold less than shadingSplitDegrees, and every fan gets its own copy of the vertex shaded with the
 * fan's area-weighted normal. Triangles under minShadingArea have unreliable normals, so they never split: they join every fan 
 * they share an edge with, and a vertex they join into a single fan shades with its smooth normal.
 * @param positions The positions of the vertices.
 * @param normals The smooth normals of the vertices (one per vertex). Used as fallback for degenerate triangles.
 * @param indices The vertex indices of the triangles.
 * @param shadingSplitDegrees The angle in degrees above which to split normals.
 * @param minShadingArea The minimum area of a triangle to consider for splitting.
 * @return A SplitNormalInfo object containing the new normals and a remapping of original vertex indices to new vertex indices.
 */
SplitNormalInfo SplitNormals( const std::vector<Vector3>& positions, const std::vector<Vector3>& normals, const std::vector<uint32_t>& indices, float shadingSplitDegrees, float minShadingArea );


/**
 * @brief Stores curvature computation settings and output references.
 */
struct Curvature
{
	/// @brief Pointer to the output vector of curvature values. May not be null when passed to ComputeCurvature.
	std::vector<float>* curvature = nullptr;
	/// @brief The number of smoothing passes to apply.
	uint32_t passes = 1;
};

/**
 * @brief Computes signed curvature per vertex: how far the vertex stands out of its quad-perimeter ring along its normal, over the ring's
 * mean edge length, so positive on ridges and negative in crevices. Each output is that raw value after its own number
 * of smoothing passes (half the vertex plus half its ring's mean), centered on the mesh's median so a gently convex
 * body reads neutral.
 * @param positions The positions of the vertices.
 * @param normals The normals of the vertices.
 * @param neighbors The quad-perimeter adjacency of the vertices.
 * @param curvature Input/output parameter: passes specified for each curvature as input, curvature vector pointers as output. Each curvature vector will be resized to the number of vertices.
 */
void ComputeCurvature( const std::vector<Vector3>& positions, const std::vector<Vector3>& normals, const PolygonNeighbors& neighbors, std::vector<Curvature>& curvature );



/**
 * @brief Occupancy and field values of a signed distance field subdivided scale-fold, stored sparsely.
 *
 * Terminology:
 * - Sample: a value of the source SDF at an integer grid point.
 * - Lattice: the source grid subdivided scale-fold. A lattice cell's value is the trilinear interpolation of the samples
 *   at cell / scale. Cells are addressed -1..m_latticeDims per axis: the lattice plus a one cell ring of empty cells.
 * - Brick: the scale^3 lattice cells that subdivide one source grid cell, i.e. lie between samples b..b + 1 per axis.
 *   Brick b holds cells b * scale..b * scale + scale - 1. Bricks are addressed -1..m_brickDims per axis; bricks -1 and
 *   m_brickDims are ring bricks that hold only ring cells.
 * - Band brick: a brick whose samples have mixed signs, or a Chebyshev-1 neighbour of one. A sign change between two
 *   lattice cells only happens in or next to a band brick, so only band bricks store per-cell data. All other bricks are
 *   uniformly solid or empty and have no field values.
 * - Slot: the index of a band brick's per-cell data in the dense cell arrays (m_cellOccupancy, m_cellField). Cell data of
 *   slot s starts at s * m_cellsPerBrick.
 * - Local offset: a cell's coordinate within its brick, 0..scale-1 per axis.
 * - Block: 2x2x2 cells, addressed by their minimum cell (-1..m_latticeDims-1 per axis). Dual vertices live in blocks.
 */
struct SparseGrid
{
	using Int3 = std::array<int32_t, 3>;

	/**
	 * @brief The 2x2x2 cells of a block, indexed by corner bits x = 1, y = 2, z = 4.
	 */
	struct BlockCells
	{
		std::array<uint8_t, 8> occupancy;
		std::array<float, 8> field; // NaN where the cell has no field value
	};

	/**
	 * @brief A band brick within a row of bricks (bricks sharing y and z).
	 */
	struct BandBrick
	{
		int32_t x; // brick x coordinate
		uint32_t slot;
	};

	/**
	 * @brief Per axis, the brick coordinate and local offset of a block's low ([0]) and high ([1]) cells. The two cells can lie
	 * in neighbouring bricks.
	 */
	struct BlockAxes
	{
		std::array<std::array<int32_t, 2>, 3> brick;
		std::array<std::array<int32_t, 2>, 3> local;
	};

	/// @brief Slot of a brick that is not in the band.
	static constexpr uint32_t s_noSlot = std::numeric_limits<uint32_t>::max();

	/**
	 * @brief Builds the grid over the field subdivided scale-fold.
	 * @param field The signed distance field to subdivide.
	 * @param scale Lattice cells per brick and axis.
	 * @param withGradients Also cache the field gradients at the samples on the corners of band bricks, for GetGradient.
	 * Ignored at scale 1.
	 * @param cancel Cancellation flag; when set, construction stops early and leaves the grid incomplete.
	 */
	SparseGrid( const Tr2SignedDistanceField& field, int32_t scale, bool withGradients, const std::atomic<bool>& cancel );

	/**
	 * @brief The brick coordinate holding a lattice cell coordinate along one axis (floor division by scale), valid from -scale up.
	 */
	int32_t GetBrickCoord( int32_t cellCoord ) const;

	/**
	 * @brief Index of a brick (-1..m_brickDims per axis) into the per-brick arrays.
	 */
	size_t GetBrickIndex( int32_t x, int32_t y, int32_t z ) const;

	/**
	 * @brief Finds the brick index of a cell (-1..m_latticeDims per axis) and the cell's index within the brick's cell data.
	 */
	void Locate( const Int3& cell, size_t& brickIndex, size_t& cellIndex ) const;

	/**
	 * @brief Whether every cell of a brick has the same occupancy, and which.
	 * @param brickIndex The brick, as returned by GetBrickIndex.
	 * @param occupancy Receives the shared occupancy when the brick is uniform.
	 */
	bool GetUniformOccupancy( size_t brickIndex, uint8_t& occupancy ) const;

	/**
	 * @brief Splits a block, addressed by its minimum cell, into its BlockAxes.
	 */
	BlockAxes GetBlockAxes( const Int3& block ) const;

	/**
	 * @brief Gathers the cells of a block, addressed by its minimum cell.
	 */
	BlockCells GetBlock( const Int3& block ) const;

	/**
	 * @brief Gathers the cells of a block from its BlockAxes.
	 */
	BlockCells GetBlock( const BlockAxes& axes ) const;

	/**
	 * @brief The gradient at a block corner (indexed as in BlockCells): the trilinear interpolation of the cached sample
	 * gradients of the corner's brick, lerped in the same order as the field values.
	 * @return False when no gradients were cached, or the corner's brick is a ring brick or not in the band.
	 */
	bool GetGradient( const BlockAxes& axes, int32_t corner, Vector3& gradient ) const;

	/**
	 * @brief The band bricks of the row of bricks at y, z (-1..m_brickDims), in ascending x.
	 */
	std::pair<const BandBrick*, const BandBrick*> GetBandRow( int32_t y, int32_t z ) const;

	/**
	 * @brief The interpolation weight of a local offset toward the brick's high samples. Field values and sample gradients both
	 * use it, so they interpolate with bit-identical weights.
	 */
	float GetLerpWeight( int32_t local ) const
	{
		return float( local ) / float( m_scale );
	}

	// Dimensions

	const Int3 m_brickDims; // bricks per axis, excluding ring bricks; equals the source grid's cells per axis
	const int32_t m_scale; // lattice cells per brick and axis
	const Int3 m_latticeDims; // lattice cells per axis, excluding ring cells; m_brickDims * m_scale
	const std::array<size_t, 3> m_brickStrides; // per-axis strides of GetBrickIndex
	const std::array<size_t, 3> m_cellStrides; // per-axis strides of a local offset within a brick's cell data
	const size_t m_cellsPerBrick; // scale^3

	// Per brick, indexed by GetBrickIndex

	std::vector<uint32_t> m_brickSlots; // the brick's slot, or s_noSlot when it is not in the band
	std::vector<uint8_t> m_brickSolid; // occupancy of all the brick's cells; only meaningful for bricks without a slot

	// Band bricks

	std::vector<uint32_t> m_bandRowOffsets; // per row of bricks, its first entry in m_bandBricks; one extra entry at the end
	std::vector<BandBrick> m_bandBricks; // the band bricks row by row; an entry's position here is its slot

	// Per slot, and per cell of a slot (indexed slot * m_cellsPerBrick + local offset). Band ring bricks keep empty cells
	// with no field values

	std::vector<uint8_t> m_slotUniform; // 1 when all the slot's cells have the same occupancy
	std::vector<uint8_t> m_cellOccupancy; // 1 for solid cells
	std::vector<float> m_cellField; // NaN where the cell has no field value

	// Cached sample gradients

	std::array<size_t, 3> m_sampleStrides = {}; // per-axis strides of m_sampleGradients
	std::vector<Vector3> m_sampleGradients; // per sample 0..m_brickDims, its field gradient where it is a corner of a non-ring band brick; empty unless requested

private:
	/**
	 * @brief Sets m_brickSolid for every brick from its corner samples.
	 * @return Per brick (indexed by GetBrickIndex), 1 when its corner samples have mixed signs.
	 */
	std::vector<uint8_t> ClassifyBricks( const Tr2SignedDistanceField& field );

	/**
	 * @brief Grows a per-brick mask by one brick in every direction, diagonals included (Chebyshev-1 dilation).
	 */
	void DilateBand( std::vector<uint8_t>& band ) const;

	/**
	 * @brief Gives every brick in the band a slot, numbered row by row, and allocates the slots' cell data as empty cells
	 * with no field value.
	 */
	void AssignSlots( const std::vector<uint8_t>& band );

	/**
	 * @brief Fills a slot's cells with the trilinear interpolation of its brick's corner samples.
	 * @param brick The brick coordinate, 0..m_brickDims-1 per axis.
	 * @param weights GetLerpWeight per local offset.
	 */
	void FillSlot( const Tr2SignedDistanceField& field, const Int3& brick, uint32_t slot, const std::vector<float>& weights );

	/**
	 * @brief Caches the field gradients of a brick's corner samples, skipping samples already cached.
	 * @param brick The brick coordinate, 0..m_brickDims-1 per axis.
	 * @param cached Per sample, 1 once its gradient is in m_sampleGradients.
	 */
	void CacheCornerGradients( const Tr2SignedDistanceField& field, const Int3& brick, std::vector<uint8_t>& cached );
};

/**
 * @brief The edges of a triangle mesh. Side k of triangle t joins its corners k and ( k + 1 ) % 3.
 */
struct MeshEdges
{
	std::vector<uint32_t> triangleEdges; // edge of every triangle side, 3 per triangle
	std::vector<std::array<uint32_t, 2>> endpoints; // lower and higher vertex index of every edge
};

/**
 * @brief Numbers the edges of a triangle mesh. The sides are bucketed by their lower vertex (counting sort), and the sides
 * of a bucket sharing their higher vertex are one edge; a bucket holds about as many sides as the vertex has neighbours,
 * so the lookups are short linear scans over contiguous memory. Edges are numbered by lower vertex, then first use.
 * @param indices The triangle indices.
 * @param vertexCount The number of vertices.
 * @return The edges.
 */
MeshEdges FindEdges( const std::vector<uint32_t>& indices, size_t vertexCount );