// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2SignedDistanceField.h"

namespace voxelUtils
{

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

}