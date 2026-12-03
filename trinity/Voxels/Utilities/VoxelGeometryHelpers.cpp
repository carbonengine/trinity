// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "VoxelGeometryHelpers.h"
#include <numeric>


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


namespace
{
/**
 * @brief Calls f( x, y, z ) for every brick, ring bricks included (-1..dims per axis), in GetBrickIndex order.
 */
template <typename F>
void ForEachBrick( const SparseGrid::Int3& dims, F&& f )
{
	for( int32_t z = -1; z <= dims[2]; ++z )
	{
		for( int32_t y = -1; y <= dims[1]; ++y )
		{
			for( int32_t x = -1; x <= dims[0]; ++x )
			{
				f( x, y, z );
			}
		}
	}
}

/**
 * @brief The offset of a cube corner from the cube's minimum corner, for corner bits x = 1, y = 2, z = 4.
 */
constexpr SparseGrid::Int3 GetCornerOffset( int32_t corner )
{
	return { corner & 1, ( corner >> 1 ) & 1, corner >> 2 };
}
}

SparseGrid::SparseGrid( const Tr2SignedDistanceField& field, int32_t scale_, bool withGradients, const std::atomic<bool>& cancel ) :
	m_brickDims( { int32_t( field.GetDimensions().width ), int32_t( field.GetDimensions().height ), int32_t( field.GetDimensions().depth ) } ),
	m_scale( scale_ ),
	m_latticeDims( { m_brickDims[0] * scale_, m_brickDims[1] * scale_, m_brickDims[2] * scale_ } ),
	m_brickStrides( { 1, size_t( m_brickDims[0] + 2 ), size_t( m_brickDims[0] + 2 ) * size_t( m_brickDims[1] + 2 ) } ),
	m_cellStrides( { 1, size_t( scale_ ), size_t( scale_ ) * size_t( scale_ ) } ),
	m_cellsPerBrick( m_cellStrides[2] * size_t( scale_ ) ),
	m_brickSlots( m_brickStrides[2] * size_t( m_brickDims[2] + 2 ), s_noSlot ),
	m_brickSolid( m_brickSlots.size(), 0 )
{
	// The band: bricks with mixed corner samples, dilated by one brick, which is where the crossing partners of their cells live
	std::vector<uint8_t> band = ClassifyBricks( field );
	DilateBand( band );
	AssignSlots( band );

	// Gradients are only interpolated within bricks; at scale 1 cells are samples and read the field's gradients directly
	withGradients = withGradients && m_scale > 1;
	std::vector<uint8_t> gradientCached;
	if( withGradients )
	{
		m_sampleStrides = { 1, size_t( m_brickDims[0] + 1 ), size_t( m_brickDims[0] + 1 ) * size_t( m_brickDims[1] + 1 ) };
		m_sampleGradients.resize( m_sampleStrides[2] * size_t( m_brickDims[2] + 1 ) );
		gradientCached.resize( m_sampleGradients.size(), 0 );
	}

	std::vector<float> weights( m_scale );
	for( int32_t i = 0; i < m_scale; ++i )
	{
		weights[i] = GetLerpWeight( i );
	}

	// Only bricks 0..m_brickDims-1 hold lattice cells; slots of ring bricks keep their empty cells
	for( int32_t bz = 0; bz < m_brickDims[2]; ++bz )
	{
		if( cancel )
		{
			return;
		}
		for( int32_t by = 0; by < m_brickDims[1]; ++by )
		{
			const auto [first, last] = GetBandRow( by, bz );
			for( auto bandBrick = first; bandBrick != last; ++bandBrick )
			{
				if( bandBrick->x < 0 || bandBrick->x >= m_brickDims[0] )
				{
					continue;
				}
				const Int3 brick = { bandBrick->x, by, bz };
				FillSlot( field, brick, bandBrick->slot, weights );
				if( withGradients )
				{
					// Cells interpolate the corner gradients on demand (GetGradient), as few are crossing ends
					CacheCornerGradients( field, brick, gradientCached );
				}
			}
		}
	}
}

std::vector<uint8_t> SparseGrid::ClassifyBricks( const Tr2SignedDistanceField& field )
{
	// Sample occupancy over -1..m_brickDims + 1 per axis, the corners of every brick including the ring
	const std::array<size_t, 3> strides = { 1, size_t( m_brickDims[0] + 3 ), size_t( m_brickDims[0] + 3 ) * size_t( m_brickDims[1] + 3 ) };
	std::vector<uint8_t> sampleSolid( strides[2] * size_t( m_brickDims[2] + 3 ) );
	size_t i = 0;
	for( int32_t z = -1; z <= m_brickDims[2] + 1; ++z )
	{
		for( int32_t y = -1; y <= m_brickDims[1] + 1; ++y )
		{
			for( int32_t x = -1; x <= m_brickDims[0] + 1; ++x, ++i )
			{
				sampleSolid[i] = field.GetValue( x, y, z ) <= 0.0 ? 1 : 0;
			}
		}
	}

	// A brick is solid when all its corner samples are, and mixed when some are
	std::vector<uint8_t> mixed( m_brickSlots.size(), 0 );
	ForEachBrick( m_brickDims, [&]( int32_t x, int32_t y, int32_t z ) {
		const size_t minCorner = size_t( x + 1 ) + strides[1] * size_t( y + 1 ) + strides[2] * size_t( z + 1 );
		int32_t solidCorners = 0;
		for( int32_t corner = 0; corner < 8; ++corner )
		{
			const Int3 offset = GetCornerOffset( corner );
			solidCorners += sampleSolid[minCorner + size_t( offset[0] ) + strides[1] * size_t( offset[1] ) + strides[2] * size_t( offset[2] )];
		}
		const size_t brick = GetBrickIndex( x, y, z );
		m_brickSolid[brick] = solidCorners == 8 ? 1 : 0;
		mixed[brick] = solidCorners > 0 && solidCorners < 8 ? 1 : 0;
	} );
	return mixed;
}

void SparseGrid::DilateBand( std::vector<uint8_t>& band ) const
{
	// Separable: dilating along each axis in turn reaches the diagonal neighbours too
	for( int axis = 0; axis < 3; ++axis )
	{
		const std::vector<uint8_t> before = band;
		const size_t stride = m_brickStrides[axis];
		ForEachBrick( m_brickDims, [&]( int32_t x, int32_t y, int32_t z ) {
			const int32_t coord = axis == 0 ? x : axis == 1 ? y :
															  z;
			const size_t i = GetBrickIndex( x, y, z );
			if( ( coord > -1 && before[i - stride] ) || ( coord < m_brickDims[axis] && before[i + stride] ) )
			{
				band[i] = 1;
			}
		} );
	}
}

void SparseGrid::AssignSlots( const std::vector<uint8_t>& band )
{
	m_bandRowOffsets.reserve( size_t( m_brickDims[1] + 2 ) * size_t( m_brickDims[2] + 2 ) + 1 );
	ForEachBrick( m_brickDims, [&]( int32_t x, int32_t y, int32_t z ) {
		if( x == -1 )
		{
			m_bandRowOffsets.push_back( uint32_t( m_bandBricks.size() ) );
		}
		const size_t brick = GetBrickIndex( x, y, z );
		if( band[brick] )
		{
			m_brickSlots[brick] = uint32_t( m_bandBricks.size() );
			m_bandBricks.push_back( { x, m_brickSlots[brick] } );
		}
	} );
	m_bandRowOffsets.push_back( uint32_t( m_bandBricks.size() ) );

	const size_t cellCount = m_bandBricks.size() * m_cellsPerBrick;
	m_slotUniform.assign( m_bandBricks.size(), 1 );
	m_cellOccupancy.assign( cellCount, 0 );
	m_cellField.assign( cellCount, std::numeric_limits<float>::quiet_NaN() );
}

void SparseGrid::FillSlot( const Tr2SignedDistanceField& field, const Int3& brick, uint32_t slot, const std::vector<float>& weights )
{
	const auto [bx, by, bz] = brick;
	const float s000 = field.GetValue( bx, by, bz );
	const float s100 = field.GetValue( bx + 1, by, bz );
	const float s010 = field.GetValue( bx, by + 1, bz );
	const float s110 = field.GetValue( bx + 1, by + 1, bz );
	const float s001 = field.GetValue( bx, by, bz + 1 );
	const float s101 = field.GetValue( bx + 1, by, bz + 1 );
	const float s011 = field.GetValue( bx, by + 1, bz + 1 );
	const float s111 = field.GetValue( bx + 1, by + 1, bz + 1 );

	// Lerped hierarchically (z edges, then y faces, then x rows) so a brick costs 4k + 2k^2 + k^3 lerps. GetGradient
	// interpolates the gradients in the same order
	size_t index = size_t( slot ) * m_cellsPerBrick;
	uint8_t anySolid = 0;
	uint8_t allSolid = 1;
	for( int32_t lz = 0; lz < m_scale; ++lz )
	{
		const float tz = weights[lz];
		const float e00 = s000 + ( s001 - s000 ) * tz;
		const float e10 = s100 + ( s101 - s100 ) * tz;
		const float e01 = s010 + ( s011 - s010 ) * tz;
		const float e11 = s110 + ( s111 - s110 ) * tz;
		for( int32_t ly = 0; ly < m_scale; ++ly )
		{
			const float ty = weights[ly];
			const float f0 = e00 + ( e01 - e00 ) * ty;
			const float f1 = e10 + ( e11 - e10 ) * ty;
			for( int32_t lx = 0; lx < m_scale; ++lx, ++index )
			{
				const float value = f0 + ( f1 - f0 ) * weights[lx];
				const uint8_t solid = value <= 0.0 ? 1 : 0;
				m_cellField[index] = value;
				m_cellOccupancy[index] = solid;
				anySolid |= solid;
				allSolid &= solid;
			}
		}
	}
	m_slotUniform[slot] = anySolid == allSolid ? 1 : 0;
}

void SparseGrid::CacheCornerGradients( const Tr2SignedDistanceField& field, const Int3& brick, std::vector<uint8_t>& cached )
{
	for( int32_t corner = 0; corner < 8; ++corner )
	{
		const Int3 offset = GetCornerOffset( corner );
		const Int3 sample = { brick[0] + offset[0], brick[1] + offset[1], brick[2] + offset[2] };
		const size_t index = size_t( sample[0] ) + m_sampleStrides[1] * size_t( sample[1] ) + m_sampleStrides[2] * size_t( sample[2] );
		if( !cached[index] )
		{
			cached[index] = 1;
			m_sampleGradients[index] = field.GetGradient( sample[0], sample[1], sample[2] );
		}
	}
}

int32_t SparseGrid::GetBrickCoord( int32_t cellCoord ) const
{
	// Shifted to non-negative so integer division floors
	return ( cellCoord + m_scale ) / m_scale - 1;
}

size_t SparseGrid::GetBrickIndex( int32_t x, int32_t y, int32_t z ) const
{
	return size_t( x + 1 ) + m_brickStrides[1] * size_t( y + 1 ) + m_brickStrides[2] * size_t( z + 1 );
}

void SparseGrid::Locate( const Int3& cell, size_t& brickIndex, size_t& cellIndex ) const
{
	brickIndex = 0;
	cellIndex = 0;
	for( int axis = 0; axis < 3; ++axis )
	{
		const int32_t b = GetBrickCoord( cell[axis] );
		brickIndex += size_t( b + 1 ) * m_brickStrides[axis];
		cellIndex += size_t( cell[axis] - b * m_scale ) * m_cellStrides[axis];
	}
}

bool SparseGrid::GetUniformOccupancy( size_t brickIndex, uint8_t& occupancy ) const
{
	const uint32_t slot = m_brickSlots[brickIndex];
	if( slot == s_noSlot )
	{
		occupancy = m_brickSolid[brickIndex];
		return true;
	}
	if( !m_slotUniform[slot] )
	{
		return false;
	}
	occupancy = m_cellOccupancy[size_t( slot ) * m_cellsPerBrick];
	return true;
}

SparseGrid::BlockAxes SparseGrid::GetBlockAxes( const Int3& block ) const
{
	BlockAxes axes;
	for( int axis = 0; axis < 3; ++axis )
	{
		const int32_t b = GetBrickCoord( block[axis] );
		const int32_t l = block[axis] - b * m_scale;
		axes.brick[axis][0] = b;
		axes.local[axis][0] = l;
		// The high cell crosses into the next brick when the low cell is the brick's last
		const bool crosses = l + 1 == m_scale;
		axes.brick[axis][1] = crosses ? b + 1 : b;
		axes.local[axis][1] = crosses ? 0 : l + 1;
	}
	return axes;
}

SparseGrid::BlockCells SparseGrid::GetBlock( const Int3& block ) const
{
	return GetBlock( GetBlockAxes( block ) );
}

SparseGrid::BlockCells SparseGrid::GetBlock( const BlockAxes& axes ) const
{
	// Per axis, the brick index and cell index contributions of the block's low and high cells
	std::array<std::array<size_t, 2>, 3> brickOffsets;
	std::array<std::array<size_t, 2>, 3> cellOffsets;
	for( int axis = 0; axis < 3; ++axis )
	{
		for( int side = 0; side < 2; ++side )
		{
			brickOffsets[axis][side] = size_t( axes.brick[axis][side] + 1 ) * m_brickStrides[axis];
			cellOffsets[axis][side] = size_t( axes.local[axis][side] ) * m_cellStrides[axis];
		}
	}
	BlockCells cells;
	for( int32_t corner = 0; corner < 8; ++corner )
	{
		const int32_t cx = corner & 1;
		const int32_t cy = ( corner >> 1 ) & 1;
		const int32_t cz = corner >> 2;
		const size_t brick = brickOffsets[0][cx] + brickOffsets[1][cy] + brickOffsets[2][cz];
		const uint32_t slot = m_brickSlots[brick];
		if( slot == s_noSlot )
		{
			cells.occupancy[corner] = m_brickSolid[brick];
			cells.field[corner] = std::numeric_limits<float>::quiet_NaN();
		}
		else
		{
			const size_t index = size_t( slot ) * m_cellsPerBrick + cellOffsets[0][cx] + cellOffsets[1][cy] + cellOffsets[2][cz];
			cells.occupancy[corner] = m_cellOccupancy[index];
			cells.field[corner] = m_cellField[index];
		}
	}
	return cells;
}

bool SparseGrid::GetGradient( const BlockAxes& axes, int32_t corner, Vector3& gradient ) const
{
	if( m_sampleGradients.empty() )
	{
		return false;
	}
	Int3 brick;
	Int3 local;
	for( int axis = 0; axis < 3; ++axis )
	{
		const int32_t bit = ( corner >> axis ) & 1;
		brick[axis] = axes.brick[axis][bit];
		if( brick[axis] < 0 || brick[axis] >= m_brickDims[axis] )
		{
			return false;
		}
		local[axis] = axes.local[axis][bit];
	}
	if( m_brickSlots[GetBrickIndex( brick[0], brick[1], brick[2] )] == s_noSlot )
	{
		return false;
	}
	// The brick's low corner sample; its other corners are one sample stride away per axis
	const Vector3* g = &m_sampleGradients[size_t( brick[0] ) + m_sampleStrides[1] * size_t( brick[1] ) + m_sampleStrides[2] * size_t( brick[2] )];
	const size_t sy = m_sampleStrides[1];
	const size_t sz = m_sampleStrides[2];
	const float tz = GetLerpWeight( local[2] );
	const Vector3 e00 = g[0] + ( g[sz] - g[0] ) * tz;
	const Vector3 e10 = g[1] + ( g[sz + 1] - g[1] ) * tz;
	const Vector3 e01 = g[sy] + ( g[sy + sz] - g[sy] ) * tz;
	const Vector3 e11 = g[sy + 1] + ( g[sy + sz + 1] - g[sy + 1] ) * tz;
	const float ty = GetLerpWeight( local[1] );
	const Vector3 f0 = e00 + ( e01 - e00 ) * ty;
	const Vector3 f1 = e10 + ( e11 - e10 ) * ty;
	gradient = f0 + ( f1 - f0 ) * GetLerpWeight( local[0] );
	return true;
}

std::pair<const SparseGrid::BandBrick*, const SparseGrid::BandBrick*> SparseGrid::GetBandRow( int32_t y, int32_t z ) const
{
	const size_t row = size_t( y + 1 ) + size_t( m_brickDims[1] + 2 ) * size_t( z + 1 );
	return { m_bandBricks.data() + m_bandRowOffsets[row], m_bandBricks.data() + m_bandRowOffsets[row + 1] };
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
