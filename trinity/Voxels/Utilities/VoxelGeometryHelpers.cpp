// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "VoxelGeometryHelpers.h"
#include <numeric>

namespace voxelUtils
{

VertexCorners::VertexCorners( size_t vertexCount, const std::vector<uint32_t>& polygons )
{
	m_offsets.assign( vertexCount + 1, 0 );
	for( auto vertex : polygons )
	{
		++m_offsets[vertex + 1];
	}
	for( size_t v = 0; v < vertexCount; ++v )
	{
		m_offsets[v + 1] += m_offsets[v];
	}
	m_neighbors.resize( polygons.size() );
	std::vector<uint32_t> cursor( m_offsets.begin(), m_offsets.end() - 1 );
	for( size_t corner = 0; corner < polygons.size(); ++corner )
	{
		m_neighbors[cursor[polygons[corner]]++] = uint32_t( corner );
	}
}

PolygonNeighbors::PolygonNeighbors( size_t vertexCount, size_t polygonVertexCount, const std::vector<uint32_t>& polygons )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	// Estimate neighbors size
	// Every polygon edge adds each endpoint to the other's ring
	m_offsets.assign( vertexCount + 1, 0 );
	for( size_t q = 0; q < polygons.size(); q += polygonVertexCount )
	{
		for( size_t i = 0; i < polygonVertexCount; ++i )
		{
			++m_offsets[polygons[q + i] + 1];
			++m_offsets[polygons[q + ( ( i + 1 ) % polygonVertexCount )] + 1];
		}
	}
	for( size_t v = 0; v < vertexCount; ++v )
	{
		m_offsets[v + 1] += m_offsets[v];
	}
	m_neighbors.resize( m_offsets[vertexCount] );

	{
		std::vector<uint32_t> cursor( m_offsets.begin(), m_offsets.end() - 1 );
		for( size_t q = 0; q < polygons.size(); q += polygonVertexCount )
		{
			for( size_t i = 0; i < polygonVertexCount; ++i )
			{
				const uint32_t a = polygons[q + i];
				const uint32_t b = polygons[q + ( ( i + 1 ) % polygonVertexCount )];
				m_neighbors[cursor[a]++] = b;
				m_neighbors[cursor[b]++] = a;
			}
		}
	}

	// Sort and dedupe each ring, compacting the rings toward the front in place
	uint32_t write = 0;
	for( size_t v = 0; v < vertexCount; ++v )
	{
		const auto first = m_neighbors.begin() + m_offsets[v];
		const auto last = m_neighbors.begin() + m_offsets[v + 1];
		std::sort( first, last );
		const auto unique = std::unique( first, last );
		m_offsets[v] = write;
		write = uint32_t( std::copy( first, unique, m_neighbors.begin() + write ) - m_neighbors.begin() );
	}
	m_offsets[vertexCount] = write;
	m_neighbors.resize( write );
}


std::vector<uint32_t> Triangulate( const std::vector<Vector3>& positions, const std::vector<uint32_t>& quads )
{
	std::vector<uint32_t> indices;
	indices.reserve( quads.size() / 4 * 6 );
	for( size_t q = 0; q < quads.size(); q += 4 )
	{
		const uint32_t i0 = quads[q];
		const uint32_t i1 = quads[q + 1];
		const uint32_t i2 = quads[q + 2];
		const uint32_t i3 = quads[q + 3];
		const auto& p0 = positions[i0];
		const auto& p1 = positions[i1];
		const auto& p2 = positions[i2];
		const auto& p3 = positions[i3];
		const float fold02 = GetFoldCosine( GetTriangleNormal( p0, p1, p2 ), GetTriangleNormal( p0, p2, p3 ) );
		const float fold13 = GetFoldCosine( GetTriangleNormal( p0, p1, p3 ), GetTriangleNormal( p1, p2, p3 ) );
		if( fold02 >= fold13 )
		{
			indices.insert( indices.end(), { i0, i1, i2, i0, i2, i3 } );
		}
		else
		{
			indices.insert( indices.end(), { i0, i1, i3, i1, i2, i3 } );
		}
	}
	return indices;
}

Vector3 GetTriangleNormal( const Vector3& p0, const Vector3& p1, const Vector3& p2 )
{
	return Cross( p1 - p0, p2 - p0 );
}

float GetFoldCosine( const Vector3& n0, const Vector3& n1 )
{
	const float lengths = std::sqrt( Dot( n0, n0 ) * Dot( n1, n1 ) );
	if( lengths <= 1e-12 )
	{
		return -2.0;
	}
	return Dot( n0, n1 ) / lengths;
}

std::vector<Vector3> ComputeNormals( const std::vector<Vector3>& positions, const std::vector<uint32_t>& indices )
{
	std::vector<Vector3> normals( positions.size(), Vector3{ 0.0, 0.0, 0.0 } );
	for( size_t t = 0; t < indices.size(); t += 3 )
	{
		const auto n = GetTriangleNormal( positions[indices[t]], positions[indices[t + 1]], positions[indices[t + 2]] );
		for( size_t i = 0; i < 3; ++i )
		{
			auto& normal = normals[indices[t + i]];
			for( int j = 0; j < 3; ++j )
			{
				normal[j] += n[j];
			}
		}
	}
	for( auto& normal : normals )
	{
		const auto length = Length( normal );
		if( length > 1e-12 )
		{
			normal /= length;
		}
		else
		{
			// Degenerate 1-ring; arbitrary but deterministic
			normal = { 0.0, 0.0, 1.0 };
		}
	}
	return normals;
}

namespace
{
struct Corner
{
	uint32_t corner;
	uint32_t triangle;
	uint32_t others[2];
};

struct TriangleCorners : public VertexNeighbors<Corner>
{
	TriangleCorners( size_t vertexCount, const std::vector<uint32_t>& indices )
	{
		const size_t triangleCount = indices.size() / 3;
		m_offsets.resize( vertexCount + 1, 0 );
		for( auto vertex : indices )
		{
			++m_offsets[vertex + 1];
		}
		for( size_t v = 0; v < vertexCount; ++v )
		{
			m_offsets[v + 1] += m_offsets[v];
		}
		m_neighbors.resize( indices.size() );
		{
			auto next = m_offsets;
			for( uint32_t triangle = 0; triangle < triangleCount; ++triangle )
			{
				const uint32_t* vertices = &indices[triangle * 3];
				for( uint32_t k = 0; k < 3; ++k )
				{
					m_neighbors[next[vertices[k]]++] = { triangle * 3 + k, triangle, { vertices[( k + 1 ) % 3], vertices[( k + 2 ) % 3] } };
				}
			}
		}
	}
};

struct TriangleNormal
{
	Vector3 normal;
	float length;
};

std::vector<TriangleNormal> ComputeTriangleNormals( const std::vector<Vector3>& positions, const std::vector<uint32_t>& indices, float minShadingArea )
{
	const size_t triangleCount = indices.size() / 3;
	std::vector<TriangleNormal> triangleNormals( triangleCount );
	for( size_t t = 0; t < triangleCount; ++t )
	{
		const auto n = GetTriangleNormal( positions[indices[t * 3]], positions[indices[t * 3 + 1]], positions[indices[t * 3 + 2]] );
		const float length = Length( n );
		triangleNormals[t] = { n, length * 0.5f < minShadingArea ? -1.f : length };
	}
	return triangleNormals;
}

void GroupTriangles( std::vector<uint32_t>& parent, const std::vector<TriangleNormal>& triangleNormals, const TriangleCorners::Span& corners, float shadingSplitCos )
{
	auto find = [&]( uint32_t i ) {
		while( parent[i] != i )
		{
			parent[i] = parent[parent[i]];
			i = parent[i];
		}
		return i;
	};

	// Two corners on the same vertex share an edge when their triangles have another vertex in common
	auto sharesEdge = []( const Corner& a, const Corner& b ) {
		return a.others[0] == b.others[0] || a.others[0] == b.others[1] || a.others[1] == b.others[0] || a.others[1] == b.others[1];
	};

	const uint32_t count = static_cast<uint32_t>( corners.size() );
	parent.resize( count );
	std::iota( parent.begin(), parent.end(), 0u );
	for( uint32_t i = 0; i < count; ++i )
	{
		const auto& a = corners[i];
		const Vector3& na = triangleNormals[a.triangle].normal;
		const float la = triangleNormals[a.triangle].length;
		for( uint32_t j = 0; j < i; ++j )
		{
			const auto& b = corners[j];
			if( !sharesEdge( a, b ) )
			{
				continue;
			}
			const float lb = triangleNormals[b.triangle].length;
			if( la < 0 || lb < 0 || Dot( na, triangleNormals[b.triangle].normal ) >= shadingSplitCos * la * lb )
			{
				parent[find( i )] = find( j );
			}
		}
	}
}
}

SplitNormalInfo SplitNormals( const std::vector<Vector3>& positions, const std::vector<Vector3>& normals, const std::vector<uint32_t>& indices, float shadingSplitDegrees, float minShadingArea )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	const size_t vertexCount = positions.size();

	const auto triangleNormals = ComputeTriangleNormals( positions, indices, minShadingArea );
	const auto vertexCorners = TriangleCorners( vertexCount, indices );

	// Two corners on the same vertex share an edge when their triangles have another vertex in common
	auto sharesEdge = []( const Corner& a, const Corner& b ) {
		return a.others[0] == b.others[0] || a.others[0] == b.others[1] || a.others[1] == b.others[0] || a.others[1] == b.others[1];
	};

	// Each output vertex is a copy of sourceVertices[copy]; the attributes are only rewritten if some vertex splits
	std::vector<uint32_t> sourceVertices;
	std::vector<Vector3> shadingNormals;
	sourceVertices.reserve( vertexCount );
	shadingNormals.reserve( vertexCount );
	std::vector<uint32_t> splitIndices( indices.size() );
	const auto shadingSplitCos = cosf( shadingSplitDegrees * 3.14159265358979323846f / 180.0f );

	// For each triangle adjacent to a given vertex stores the index of this triangle or the index of a triangle that is in the same fan as this triangle
	std::vector<uint32_t> parent;
	// Normals for each fan, and the index of the copy for each fan; the copy is the first triangle in the fan
	std::vector<Vector3> sums;
	std::vector<uint32_t> copies;
	auto find = [&]( uint32_t i ) {
		while( parent[i] != i )
		{
			parent[i] = parent[parent[i]];
			i = parent[i];
		}
		return i;
	};
	bool unchanged = true;
	for( size_t v = 0; v < vertexCount; ++v )
	{
		const auto corners = vertexCorners[v];
		const uint32_t count = static_cast<uint32_t>( corners.size() );

		GroupTriangles( parent, triangleNormals, corners, shadingSplitCos );

		sums.assign( count, Vector3( 0.f, 0.f, 0.f ) );
		for( uint32_t i = 0; i < count; ++i )
		{
			sums[find( i )] += triangleNormals[corners[i].triangle].normal;
		}
		copies.assign( count, std::numeric_limits<uint32_t>::max() );
		for( uint32_t i = 0; i < count; ++i )
		{
			const uint32_t root = find( i );
			if( copies[root] == std::numeric_limits<uint32_t>::max() )
			{
				// A degenerate fan shades with the smooth normal
				Vector3 shading = normals[v];
				const float length = Length( sums[root] );
				if( length > 1e-12 )
				{
					shading = sums[root] / length;
				}
				copies[root] = uint32_t( sourceVertices.size() );
				sourceVertices.push_back( uint32_t( v ) );
				shadingNormals.push_back( shading );
			}
			splitIndices[corners[i].corner] = copies[root];
		}
		// A vertex with no triangles has no copy, one with several fans has several
		unchanged = unchanged && sourceVertices.size() == v + 1;
	}

	// When every vertex is its own only copy, the attributes and indices are unchanged
	if( unchanged )
	{
		splitIndices.clear();
		sourceVertices.clear();
	}
	return { shadingNormals, splitIndices, sourceVertices };
}

namespace
{
/**
 * @brief Returns a copy of the input values shifted so their median becomes 0.
 * @param values The input vector of float values to center on the median.
 * @return A vector where each element is the original value minus the median; returns the input unchanged if the vector is empty.
 */
std::vector<float> CentreOnMedian( std::vector<float> values )
{
	if( values.empty() )
	{
		return values;
	}
	auto sorted = values;
	std::nth_element( sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end() );
	const float median = sorted[sorted.size() / 2];
	for( auto& value : values )
	{
		value -= median;
	}
	return values;
}
}

void ComputeCurvature( const std::vector<Vector3>& positions, const std::vector<Vector3>& normals, const PolygonNeighbors& neighbors, std::vector<Curvature>& curvature )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	if( curvature.empty() )
	{
		return;
	}

	const size_t vertexCount = positions.size();

	std::vector<float> level( vertexCount, 0.f );
	for( size_t i = 0; i < vertexCount; ++i )
	{
		const auto& ring = neighbors[i];
		if( ring.empty() )
		{
			continue;
		}
		const Vector3& p = positions[i];
		Vector3 centroid = { 0.0, 0.0, 0.0 };
		float edge = 0;
		for( auto neighbor : ring )
		{
			centroid += positions[neighbor];
			edge += Length( positions[neighbor] - p );
		}
		const float count = float( ring.size() );
		edge /= count;
		if( edge > 1e-9f )
		{
			level[i] = Dot( p - centroid / count, normals[i] ) / edge;
		}
	}

	auto maxPasses = std::max_element( curvature.begin(), curvature.end(), []( const Curvature& a, const Curvature& b ) { return a.passes < b.passes; } )->passes;

	std::vector<float> below( vertexCount );
	for( uint32_t pass = 1; pass <= maxPasses; ++pass )
	{
		level.swap( below );
		for( size_t i = 0; i < vertexCount; ++i )
		{
			const auto& ring = neighbors[i];
			if( ring.empty() )
			{
				level[i] = below[i];
				continue;
			}
			float sum = 0;
			for( auto neighbor : ring )
			{
				sum += below[neighbor];
			}
			level[i] = 0.5f * below[i] + 0.5f * sum / float( ring.size() );
		}
		for( auto& c : curvature )
		{
			if( c.passes == pass )
			{
				*c.curvature = CentreOnMedian( level );
			}
		}
	}
}



MeshEdges FindEdges( const std::vector<uint32_t>& indices, size_t vertexCount )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	struct Side
	{
		uint32_t hi;
		uint32_t side;
	};
	const size_t sideCount = indices.size();
	auto sideEnds = [&]( size_t side ) {
		const uint32_t u = indices[side];
		const uint32_t v = indices[side % 3 == 2 ? side - 2 : side + 1];
		return std::array<uint32_t, 2>{ std::min( u, v ), std::max( u, v ) };
	};

	// ends[v] first counts the sides whose lower vertex is v, then is the end of v's bucket in sides
	std::vector<uint32_t> ends( vertexCount + 1, 0 );
	for( size_t side = 0; side < sideCount; ++side )
	{
		++ends[sideEnds( side )[0] + 1];
	}
	std::partial_sum( ends.begin(), ends.end(), ends.begin() );
	std::vector<Side> sides( sideCount );
	for( size_t side = 0; side < sideCount; ++side )
	{
		const auto [lo, hi] = sideEnds( side );
		sides[ends[lo]++] = { hi, uint32_t( side ) };
	}
	// The fill moved each bucket start to the next bucket's start, so bucket v is now [ ends[v - 1], ends[v] )

	MeshEdges edges;
	edges.triangleEdges.resize( sideCount );
	edges.endpoints.reserve( sideCount / 2 + 1 );
	uint32_t begin = 0;
	for( uint32_t lo = 0; lo < vertexCount; ++lo )
	{
		const uint32_t end = ends[lo];
		for( uint32_t p = begin; p < end; ++p )
		{
			uint32_t q = begin;
			while( q < p && sides[q].hi != sides[p].hi )
			{
				++q;
			}
			if( q < p )
			{
				edges.triangleEdges[sides[p].side] = edges.triangleEdges[sides[q].side];
			}
			else
			{
				edges.triangleEdges[sides[p].side] = uint32_t( edges.endpoints.size() );
				edges.endpoints.push_back( { lo, sides[p].hi } );
			}
		}
		begin = end;
	}
	return edges;
}

}