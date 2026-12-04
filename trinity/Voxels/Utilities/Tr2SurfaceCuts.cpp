// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2SurfaceCuts.h"
#include "VoxelGeometryHelpers.h"
#include <queue>

namespace
{
constexpr float s_pi = 3.14159265358979f;

// Facets. Seeds sit one per spacing cube, jittered by s_facetJitter of it; each seed's plane is its surface point's tangent
// tilted by up to s_facetTilt and sunk the facet depth (scaled s_facetDepthMin..1 per seed) inside.
constexpr float s_facetJitter = 0.8f;
constexpr float s_facetTilt = 0.18f;
constexpr float s_facetDepthMin = 0.6f;
// A cut fades from full at s_facetFade of the spacing from its seed to nothing at one spacing, so it cannot flatten a
// concave region, and every plane that can reach a point is among the 27 seed cells around it
constexpr float s_facetFade = 0.6f;
// Seeds whose surface point is further than this * spacing get no plane
constexpr float s_facetSnap = 0.75f;
// A plane only cuts surface facing roughly its own way (full within 25 degrees, none past 40), so a plane seeded beside a
// ledge does not chew the ledge face into patches
const float s_facetAlignFull = std::cos( 25.f * s_pi / 180.f );
const float s_facetAlignNone = std::cos( 40.f * s_pi / 180.f );
// Newton projection of a seed onto the surface
constexpr int s_snapIterations = 8;
constexpr float s_snapTolerance = 0.02f; // |field| at which a projected seed counts as on the surface
constexpr float s_snapMinGradient = 0.2f; // weaker gradients have no reliable tangent plane

// Cleaves. A bite's cap depth is the cleave depth scaled into [s_cleaveDepthMin, 1], its plane leans [s_cleaveTiltMin,
// s_cleaveTiltMax] off the surface normal at its anchor, and it cuts within [s_cleaveReachMin,  s_cleaveReachMax] of the
// anchor, at most s_cleaveReachRadius of the anchor's distance from the grid centre, so a small shape takes small bites
constexpr uint32_t s_cleaveCountMin = 14;
constexpr uint32_t s_cleaveCountMax = 24;
constexpr float s_cleaveDepthMin = 0.35f;
constexpr float s_cleaveTiltMin = 0.f;
constexpr float s_cleaveTiltMax = 15.f * s_pi / 180.f;
constexpr float s_cleaveReachMin = 2.f;
constexpr float s_cleaveReachMax = 10.f;
constexpr float s_cleaveReachRadius = 0.35f;
// Toward its edge a bite's cut is held under a cone, ( reach - distance ) * s_cleaveSlope, so it fades out no faster
// than the mesh can draw and meets the surface in a crisp kink
constexpr float s_cleaveSlope = 0.6f;
// A bite only cuts surface facing its side, so it does not reach a lobe behind it
constexpr float s_cleaveFacingMin = 0.f;
constexpr uint32_t s_cleaveSalt = 0x5C1EA7;
// Anchor search along a bite's direction: steps out from the grid centre, then bisection on the outermost crossing
constexpr float s_supportStep = 0.5f;
constexpr int s_supportBisect = 12;

constexpr float s_cutRampSlope = 0.6f; // a cut grows at most this much per cell of mesh distance from a feature
constexpr float s_featureCos = 0.70710678f; // cos 45 degrees: quads parting wider than this meet at a feature edge
static constexpr std::array<float, 4> s_cutFractions = { 1.f, 0.5f, 0.25f, 0.f }; // the fractions of its cut a vertex steps down
static constexpr int s_unfoldRounds = 3; // rounds of fold repair before a turned over quad's corners go uncut

// Deterministic 24-bit hash of an integer lattice cell
uint32_t LatticeHash24( int32_t x, int32_t y, int32_t z, uint32_t salt )
{
	uint32_t h = ( uint32_t( x ) * 73856093u ) ^ ( uint32_t( y ) * 19349663u ) ^ ( uint32_t( z ) * 83492791u ) ^ ( salt * 2654435761u );
	h = ( h ^ ( h >> 15 ) ) * 2246822519u;
	h = ( h ^ ( h >> 13 ) ) * 3266489917u;
	return ( h ^ ( h >> 16 ) ) & 0xffffff;
}

// LatticeHash24 scaled to [0, 1)
float Hash01( int32_t x, int32_t y, int32_t z, uint32_t salt )
{
	return LatticeHash24( x, y, z, salt ) / float( 0x1000000 );
}

float SmoothStep( float t )
{
	return t * t * ( 3.f - 2.f * t );
}

// `normal` turned by `angle` toward the direction `spin` radians round it
Vector3 Tilted( const Vector3& normal, float angle, float spin )
{
	const Vector3 helper = std::abs( normal.x ) < 0.9f ? Vector3( 1.f, 0.f, 0.f ) : Vector3( 0.f, 1.f, 0.f );
	const Vector3 u = Normalize( Cross( normal, helper ) );
	const Vector3 v = Cross( normal, u );
	const Vector3 side = u * std::cos( spin ) + v * std::sin( spin );
	return Normalize( normal * std::cos( angle ) + side * std::sin( angle ) );
}

/**
 * @brief Computes the area-weighted normal of a quad from its diagonals, outward by the emitted winding.
 * @param positions A vector of vertex positions.
 * @param quads A flat array of vertex indices where each consecutive group of 4 indices defines one quad.
 * @param q The index of the quad to compute the normal for.
 * @return The area-weighted normal vector of the specified quad.
 */
Vector3 GetQuadNormal( const std::vector<Vector3>& positions, const std::vector<uint32_t>& quads, size_t q )
{
	const Vector3& p0 = positions[quads[q * 4]];
	const Vector3& p1 = positions[quads[q * 4 + 1]];
	const Vector3& p2 = positions[quads[q * 4 + 2]];
	const Vector3& p3 = positions[quads[q * 4 + 3]];
	return Cross( p2 - p0, p3 - p1 );
}

/**
 * @brief Finds each vertex's facing, the normalized sum of its quads' normals (area-weighted, as quad normals are), and
 * whether it is a feature: a vertex where two of its quads part wider than s_featureCos, or whose facing is degenerate.
 * @param quadNormals Per quad, its unnormalized normal (GetQuadNormal).
 * @param corners The quad corners of each vertex.
 * @param facing Output: per vertex, its unit facing, or zero where it is degenerate.
 * @param feature Output: per vertex, 1 when it is a feature.
 */
void ClassifyVertices( const std::vector<Vector3>& quadNormals, const voxelUtils::VertexCorners& corners, std::vector<Vector3>& facing, std::vector<uint8_t>& feature )
{
	const size_t vertexCount = corners.size();
	std::vector<float> quadNormalLengths( quadNormals.size() );
	for( size_t q = 0; q < quadNormals.size(); ++q )
	{
		quadNormalLengths[q] = Length( quadNormals[q] );
	}

	facing.assign( vertexCount, Vector3( 0.f, 0.f, 0.f ) );
	feature.assign( vertexCount, 0 );
	for( size_t v = 0; v < vertexCount; ++v )
	{
		const auto vertexCorners = corners[v];
		Vector3 sum( 0.f, 0.f, 0.f );
		// The smallest cosine between any two of the vertex's quads
		float spread = 1;
		for( size_t i = 0; i < vertexCorners.size(); ++i )
		{
			const uint32_t qa = vertexCorners[i] / 4;
			sum += quadNormals[qa];
			for( size_t j = i + 1; j < vertexCorners.size(); ++j )
			{
				const uint32_t qb = vertexCorners[j] / 4;
				const float lengths = quadNormalLengths[qa] * quadNormalLengths[qb];
				if( lengths > 1e-12 )
				{
					spread = std::min( spread, Dot( quadNormals[qa], quadNormals[qb] ) / lengths );
				}
			}
		}
		const float length = Length( sum );
		feature[v] = spread < s_featureCos || length <= 1e-12 ? 1 : 0;
		if( length > 1e-12 )
		{
			facing[v] = sum / length;
		}
	}
}

/**
 * @brief Mesh distance in grid cells from each vertex to the nearest feature vertex, along quad edges (Dijkstra). Distances
 * of maxDistance and beyond are left infinite.
 * @param positions The mesh vertex positions.
 * @param quads Quad index buffer, 4 indices per quad.
 * @param corners The quad corners of each vertex.
 * @param feature Per vertex, 1 when it is a feature; features are the sources, at distance 0.
 * @param positionScale Grid cells per position unit, converting edge lengths to grid cells.
 * @param maxDistance The distance, in grid cells, at which the search stops.
 * @return Per vertex, its distance in grid cells, or infinity when it is maxDistance or more.
 */
std::vector<float> GetFeatureDistances( const std::vector<Vector3>& positions, const std::vector<uint32_t>& quads, const voxelUtils::VertexCorners& corners, const std::vector<uint8_t>& feature, float positionScale, float maxDistance )
{
	const size_t vertexCount = positions.size();
	std::vector<float> distances( vertexCount, std::numeric_limits<float>::infinity() );
	using QueueEntry = std::pair<float, uint32_t>;
	std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> queue;
	for( size_t v = 0; v < vertexCount; ++v )
	{
		if( feature[v] )
		{
			distances[v] = 0;
			queue.push( { 0.f, uint32_t( v ) } );
		}
	}
	while( !queue.empty() )
	{
		const auto [distance, v] = queue.top();
		queue.pop();
		if( distance > distances[v] )
		{
			// Stale entry, the vertex was reached shorter since
			continue;
		}
		for( uint32_t corner : corners[v] )
		{
			// The vertex's edge neighbours in this quad: the next and previous corners
			const uint32_t quadStart = corner & ~3u;
			for( uint32_t step : { 1u, 3u } )
			{
				const uint32_t neighbor = quads[quadStart + ( ( corner + step ) & 3 )];
				const float d = distance + Length( positions[neighbor] - positions[v] ) * positionScale;
				if( d < distances[neighbor] && d < maxDistance )
				{
					distances[neighbor] = d;
					queue.push( { d, neighbor } );
				}
			}
		}
	}
	return distances;
}

/**
 * @brief The full cut of each vertex, in position units: the surface cut along its facing, limited to s_cutRampSlope per
 * grid cell of distance from the nearest feature. Features are not cut.
 * @param surfaceCuts The cuts of the full resolution field.
 * @param positionScale Grid cells per position unit; positions p sit at p * positionScale + ( positionScale - 1 ) / 2 in grid space.
 * @param positions The uncut mesh vertex positions.
 * @param facing Per vertex, its unit facing (ClassifyVertices), the direction the surface cut is looked up along.
 * @param feature Per vertex, 1 when it is a feature (ClassifyVertices).
 * @param featureDistance Per vertex, its distance in grid cells to the nearest feature (GetFeatureDistances).
 * @return Per vertex, its full cut in position units; zero for features.
 */
std::vector<Vector3> GetCuts( const Tr2SurfaceCuts& surfaceCuts, float positionScale, const std::vector<Vector3>& positions, const std::vector<Vector3>& facing, const std::vector<uint8_t>& feature, const std::vector<float>& featureDistance )
{
	const size_t vertexCount = positions.size();
	const float gridOffset = ( positionScale - 1.f ) * 0.5f;
	std::vector<Vector3> cuts( vertexCount, Vector3( 0.f, 0.f, 0.f ) );
	for( size_t v = 0; v < vertexCount; ++v )
	{
		if( feature[v] )
		{
			continue;
		}
		const Vector3 gridPosition = positions[v] * positionScale + Vector3( gridOffset, gridOffset, gridOffset );
		Vector3 cut = surfaceCuts.GetCut( gridPosition, facing[v] );
		const float length = Length( cut );
		const float limit = s_cutRampSlope * featureDistance[v];
		if( length > limit )
		{
			cut *= limit / length;
		}
		cuts[v] = cut / positionScale;
	}
	return cuts;
}

/**
 * @brief Moves each vertex by a fraction of its cut, s_cutFractions[step], stepping vertices down until no quad is turned
 * over against its uncut normal. Each round, every turned over quad steps down its corner with the most cut left; a round
 * only reads the previous round's placement. In the final round (s_unfoldRounds), every corner of a quad still turned
 * over goes uncut instead.
 * @param quads Quad index buffer, 4 indices per quad.
 * @param quadNormals Per quad, its unnormalized normal before cutting (GetQuadNormal).
 * @param cuts Per vertex, its full cut in position units (GetCuts).
 * @param positions Input: the uncut vertex positions. Output: the positions with the placed fractions of their cuts.
 */
void PlaceCuts( const std::vector<uint32_t>& quads, const std::vector<Vector3>& quadNormals, const std::vector<Vector3>& cuts, std::vector<Vector3>& positions )
{
	const size_t vertexCount = positions.size();
	const std::vector<Vector3> uncut = positions;
	constexpr uint8_t uncutStep = uint8_t( s_cutFractions.size() - 1 );
	std::vector<uint8_t> steps( vertexCount, 0 );
	const auto place = [&]( size_t v ) {
		positions[v] = uncut[v] + cuts[v] * s_cutFractions[steps[v]];
	};
	const auto hasCutLeft = [&]( uint32_t v ) {
		return steps[v] != uncutStep && Dot( cuts[v], cuts[v] ) != 0;
	};
	const auto isTurnedOver = [&]( size_t q ) {
		const Vector3& uncutNormal = quadNormals[q];
		if( Dot( uncutNormal, uncutNormal ) <= 1e-24 )
		{
			// A degenerate uncut quad has no side to keep
			return false;
		}
		// Written so a NaN normal counts as turned over
		return !( Dot( GetQuadNormal( positions, quads, q ), uncutNormal ) > 0 );
	};

	for( size_t v = 0; v < vertexCount; ++v )
	{
		place( v );
	}
	// Per vertex, the step it moves to at the end of the round; 0 when it stays
	std::vector<uint8_t> nextSteps( vertexCount, 0 );
	for( int round = 0; round <= s_unfoldRounds; ++round )
	{
		const bool finalRound = round == s_unfoldRounds;
		bool changed = false;
		for( size_t q = 0; q < quadNormals.size(); ++q )
		{
			if( !isTurnedOver( q ) )
			{
				continue;
			}
			const uint32_t* quad = &quads[q * 4];
			if( finalRound )
			{
				for( size_t i = 0; i < 4; ++i )
				{
					if( hasCutLeft( quad[i] ) )
					{
						nextSteps[quad[i]] = uncutStep;
						changed = true;
					}
				}
				continue;
			}
			// The corner with the most cut left, i.e. on the lowest step
			int64_t pick = -1;
			for( size_t i = 0; i < 4; ++i )
			{
				if( hasCutLeft( quad[i] ) && ( pick < 0 || steps[quad[i]] < steps[pick] ) )
				{
					pick = quad[i];
				}
			}
			if( pick >= 0 )
			{
				nextSteps[pick] = uint8_t( steps[pick] + 1 );
				changed = true;
			}
		}
		if( !changed )
		{
			break;
		}
		for( size_t v = 0; v < vertexCount; ++v )
		{
			if( nextSteps[v] > steps[v] )
			{
				steps[v] = nextSteps[v];
				place( v );
			}
			nextSteps[v] = 0;
		}
	}
}

}


Tr2SurfaceCuts::Tr2SurfaceCuts( const Tr2SignedDistanceField& field, const Tr2VoxelData::Dimensions& dimensions, const Tr2SurfaceCutParams& params ) :
	m_field( field ),
	m_params( params ),
	m_center( ( float( dimensions.width ) - 1.f ) * 0.5f, ( float( dimensions.height ) - 1.f ) * 0.5f, ( float( dimensions.depth ) - 1.f ) * 0.5f ),
	m_searchRadius( 0.5f * Length( Vector3( float( dimensions.width ), float( dimensions.height ), float( dimensions.depth ) ) ) ),
	m_seedMin( { 0, 0, 0 } ),
	m_seedCount( { 0, 0, 0 } )
{
	if( m_params.HasFacets() )
	{
		// Seed cells whose 27 cell ring covers every dual vertex, which sit within a cell of the grid
		const Int3 dims = { int32_t( dimensions.width ), int32_t( dimensions.height ), int32_t( dimensions.depth ) };
		for( int axis = 0; axis < 3; ++axis )
		{
			m_seedMin[axis] = int32_t( std::floor( -1.5f / m_params.facetSpacing ) ) - 1;
			const int32_t seedMax = int32_t( std::floor( ( dims[axis] + 0.5f ) / m_params.facetSpacing ) ) + 1;
			m_seedCount[axis] = seedMax - m_seedMin[axis] + 1;
		}
		m_facetStates.resize( size_t( m_seedCount[0] ) * m_seedCount[1] * m_seedCount[2], FacetState::Unbuilt );
		m_facets.resize( m_facetStates.size() );
		m_facetRings.resize( m_facetStates.size() * 8 );
	}
	if( m_params.HasCleaves() )
	{
		m_cleaves = CreateCleaves();
	}
}

Vector3 Tr2SurfaceCuts::GetCut( const Vector3& point, const Vector3& facing ) const
{
	Vector3 facetNormal;
	Vector3 cleaveNormal;
	const float facetCut = m_params.HasFacets() ? GetFacetCut( point, facing, facetNormal ) : 0.f;
	const float cleaveCut = m_params.HasCleaves() ? GetCleaveCut( point, facing, cleaveNormal ) : 0.f;
	if( facetCut <= 0.f && cleaveCut <= 0.f )
	{
		return Vector3( 0.f, 0.f, 0.f );
	}
	return facetCut >= cleaveCut ? facetNormal * -facetCut : cleaveNormal * -cleaveCut;
}

float Tr2SurfaceCuts::GetFacetCut( const Vector3& point, const Vector3& facing, Vector3& normal ) const
{
	const float spacing = m_params.facetSpacing;
	const Vector3 scaled = point / spacing;
	const Int3 cell = { int32_t( std::floor( scaled.x ) ), int32_t( std::floor( scaled.y ) ), int32_t( std::floor( scaled.z ) ) };
	// A facet reaches one spacing from its seed. The margin keeps this bound outside the exact reach test below
	const float reachSq = spacing * spacing * 1.001f;
	float best = 0.f;
	auto consider = [&]( const Facet& facet ) {
		const Vector3 offset = point - facet.seed;
		if( Dot( offset, offset ) >= reachSq )
		{
			return;
		}
		float above = Dot( facet.normal, point ) - facet.offset;
		if( above <= best )
		{
			return;
		}
		const float reach = Length( offset ) / spacing;
		if( reach >= 1.f )
		{
			return;
		}
		if( reach > s_facetFade )
		{
			above *= 1.f - SmoothStep( ( reach - s_facetFade ) / ( 1.f - s_facetFade ) );
		}
		const float align = Dot( facet.normal, facing );
		if( align <= s_facetAlignNone )
		{
			return;
		}
		if( align < s_facetAlignFull )
		{
			above *= SmoothStep( ( align - s_facetAlignNone ) / ( s_facetAlignFull - s_facetAlignNone ) );
		}
		if( above > best )
		{
			best = above;
			normal = facet.normal;
		}
	};
	auto forEachRingFacet = [&]( auto&& visit ) {
		for( int32_t dx = -1; dx <= 1; ++dx )
		{
			for( int32_t dy = -1; dy <= 1; ++dy )
			{
				for( int32_t dz = -1; dz <= 1; ++dz )
				{
					if( const Facet* facet = GetFacet( { cell[0] + dx, cell[1] + dy, cell[2] + dz } ) )
					{
						visit( *facet );
					}
				}
			}
		}
	};

	size_t index;
	if( !GetSeedIndex( cell, index ) )
	{
		// Off the seed grid, which a dual vertex never is
		forEachRingFacet( consider );
		return std::min( best, m_params.facetMaxCut );
	}
	// The half of the cell the point sits in along each axis
	uint32_t octant = 0;
	for( int axis = 0; axis < 3; ++axis )
	{
		if( scaled[axis] - float( cell[axis] ) >= 0.5f )
		{
			octant |= 1u << axis;
		}
	}
	FacetRing& ring = m_facetRings[index * 8 + octant];
	if( ring.count == s_unbuiltRing )
	{
		// The ring's facets that reach into the octant, padded against rounding at its faces. Same order as the ring
		// walk, so ties between equally deep cuts resolve the same way
		Vector3 boxMin;
		Vector3 boxMax;
		for( int axis = 0; axis < 3; ++axis )
		{
			const float low = float( cell[axis] ) + ( octant >> axis & 1u ? 0.5f : 0.f );
			boxMin[axis] = ( low - 0.01f ) * spacing;
			boxMax[axis] = ( low + 0.51f ) * spacing;
		}
		ring.begin = uint32_t( m_ringFacets.size() );
		forEachRingFacet( [&]( const Facet& facet ) {
			float distanceSq = 0.f;
			for( int axis = 0; axis < 3; ++axis )
			{
				const float d = std::max( { boxMin[axis] - facet.seed[axis], facet.seed[axis] - boxMax[axis], 0.f } );
				distanceSq += d * d;
			}
			if( distanceSq < reachSq )
			{
				m_ringFacets.push_back( facet );
			}
		} );
		ring.count = uint32_t( m_ringFacets.size() ) - ring.begin;
	}
	const Facet* facets = m_ringFacets.data() + ring.begin;
	for( uint32_t i = 0; i < ring.count; ++i )
	{
		consider( facets[i] );
	}
	return std::min( best, m_params.facetMaxCut );
}

float Tr2SurfaceCuts::GetCleaveCut( const Vector3& point, const Vector3& facing, Vector3& normal ) const
{
	float best = 0.f;
	for( const auto& cleave : m_cleaves )
	{
		float above = Dot( cleave.normal, point ) - cleave.offset;
		if( above <= best )
		{
			continue;
		}
		const float distance = Length( point - cleave.anchor );
		if( distance >= cleave.reach || Dot( cleave.normal, facing ) <= s_cleaveFacingMin )
		{
			continue;
		}
		above = std::min( above, ( cleave.reach - distance ) * s_cleaveSlope );
		if( above > best )
		{
			best = above;
			normal = cleave.normal;
		}
	}
	return std::min( best, m_params.cleaveDepth );
}

bool Tr2SurfaceCuts::GetSeedIndex( const Int3& cell, size_t& index ) const
{
	index = 0;
	size_t stride = 1;
	for( int axis = 0; axis < 3; ++axis )
	{
		const int32_t c = cell[axis] - m_seedMin[axis];
		if( c < 0 || c >= m_seedCount[axis] )
		{
			return false;
		}
		index += size_t( c ) * stride;
		stride *= size_t( m_seedCount[axis] );
	}
	return true;
}

const Tr2SurfaceCuts::Facet* Tr2SurfaceCuts::GetFacet( const Int3& cell ) const
{
	size_t index;
	if( !GetSeedIndex( cell, index ) )
	{
		return nullptr;
	}
	if( m_facetStates[index] == FacetState::Unbuilt )
	{
		auto facet = CreateFacet( cell );
		m_facetStates[index] = facet ? FacetState::Built : FacetState::Empty;
		if( facet )
		{
			m_facets[index] = *facet;
		}
	}
	return m_facetStates[index] == FacetState::Built ? &m_facets[index] : nullptr;
}

std::optional<Tr2SurfaceCuts::Facet> Tr2SurfaceCuts::CreateFacet( const Int3& cell ) const
{
	const float spacing = m_params.facetSpacing;
	const uint32_t salt = m_params.seed & 0x7fffffff;
	Vector3 seed;
	for( int axis = 0; axis < 3; ++axis )
	{
		seed[axis] = spacing * ( float( cell[axis] ) + 0.5f + s_facetJitter * ( Hash01( cell[0], cell[1], cell[2], salt + axis ) - 0.5f ) );
	}
	// The field is distance-like (about 1 per cell), so a seed this far from the surface cannot snap to it
	if( std::abs( m_field.Sample( seed ) ) > 1.5f * s_facetSnap * spacing )
	{
		return std::nullopt;
	}

	// Newton steps onto the surface
	Vector3 surface = seed;
	float value = 0.f;
	Vector3 gradient;
	float gradientSq = 0.f;
	for( int i = 0; i < s_snapIterations; ++i )
	{
		value = m_field.Sample( surface );
		gradient = m_field.SampleGradient( surface );
		gradientSq = Dot( gradient, gradient );
		if( gradientSq < 1e-6f )
		{
			return std::nullopt;
		}
		if( std::abs( value ) < s_snapTolerance )
		{
			break;
		}
		surface -= gradient * ( value / gradientSq );
	}
	const float gradientLength = std::sqrt( gradientSq );
	if( std::abs( value ) >= s_snapTolerance || gradientLength < s_snapMinGradient || Length( surface - seed ) > s_facetSnap * spacing )
	{
		return std::nullopt;
	}

	Vector3 normal = gradient / gradientLength;
	for( int axis = 0; axis < 3; ++axis )
	{
		normal[axis] += s_facetTilt * 2.f * ( Hash01( cell[0], cell[1], cell[2], salt + 3 + axis ) - 0.5f );
	}
	normal = Normalize( normal );
	const float depth = m_params.facetDepth * ( s_facetDepthMin + ( 1.f - s_facetDepthMin ) * Hash01( cell[0], cell[1], cell[2], salt + 6 ) );
	return Facet{ seed, normal, Dot( normal, surface ) - depth };
}

std::vector<Tr2SurfaceCuts::Cleave> Tr2SurfaceCuts::CreateCleaves() const
{
	const uint32_t salt = ( m_params.seed & 0x7fffffff ) + s_cleaveSalt;
	auto hash = [&]( uint32_t i, uint32_t offset ) {
		return Hash01( int32_t( i ), 0, 0, salt + offset );
	};
	const uint32_t count = s_cleaveCountMin + uint32_t( hash( 0, 7 ) * float( s_cleaveCountMax - s_cleaveCountMin + 1 ) );
	std::vector<Cleave> cleaves;
	for( uint32_t i = 0; i < count; ++i )
	{
		// Uniform on the sphere
		const float z = 2.f * hash( i, 0 ) - 1.f;
		const float angle = 2.f * s_pi * hash( i, 1 );
		const float r = std::sqrt( std::max( 1.f - z * z, 0.f ) );
		const auto anchor = FindAnchor( Vector3( r * std::cos( angle ), r * std::sin( angle ), z ) );
		if( !anchor )
		{
			continue;
		}
		const auto surfaceNormal = GetSurfaceNormal( *anchor );
		if( !surfaceNormal )
		{
			continue;
		}
		const float tilt = s_cleaveTiltMin + ( s_cleaveTiltMax - s_cleaveTiltMin ) * hash( i, 2 );
		const Vector3 normal = Tilted( *surfaceNormal, tilt, 2.f * s_pi * hash( i, 3 ) );
		const float cap = m_params.cleaveDepth * ( s_cleaveDepthMin + ( 1.f - s_cleaveDepthMin ) * hash( i, 4 ) );
		float reach = s_cleaveReachMin + ( s_cleaveReachMax - s_cleaveReachMin ) * hash( i, 5 );
		reach = std::min( reach, s_cleaveReachRadius * Length( *anchor - m_center ) );
		cleaves.push_back( { *anchor, normal, Dot( normal, *anchor ) - cap, reach } );
	}
	return cleaves;
}

std::optional<Vector3> Tr2SurfaceCuts::FindAnchor( const Vector3& direction ) const
{
	// The outermost solid to empty crossing on the ray from the grid center
	std::optional<float> lastSolid;
	for( float t = 0.f; t <= m_searchRadius; t += s_supportStep )
	{
		if( m_field.Sample( m_center + direction * t ) <= 0.f )
		{
			lastSolid = t;
		}
	}
	if( !lastSolid )
	{
		return std::nullopt;
	}
	float lo = *lastSolid;
	float hi = lo + s_supportStep;
	for( int i = 0; i < s_supportBisect; ++i )
	{
		const float mid = 0.5f * ( lo + hi );
		if( m_field.Sample( m_center + direction * mid ) <= 0.f )
		{
			lo = mid;
		}
		else
		{
			hi = mid;
		}
	}
	return m_center + direction * ( 0.5f * ( lo + hi ) );
}

std::optional<Vector3> Tr2SurfaceCuts::GetSurfaceNormal( const Vector3& point ) const
{
	const Vector3 gradient = m_field.SampleGradient( point );
	const float length = Length( gradient );
	if( length < 1e-6f )
	{
		return std::nullopt;
	}
	return gradient / length;
}


void ApplySurfaceCuts( const Tr2SurfaceCuts& surfaceCuts, const Tr2SurfaceCutParams& cutParams, float positionScale, std::vector<Vector3>& positions, const std::vector<uint32_t>& quads, const std::atomic<bool>& cancel )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	if( !cutParams.IsEnabled() || quads.empty() )
	{
		return;
	}
	// Normals of the uncut quads, which the cuts must not turn over
	std::vector<Vector3> quadNormals( quads.size() / 4 );
	for( size_t q = 0; q < quadNormals.size(); ++q )
	{
		quadNormals[q] = GetQuadNormal( positions, quads, q );
	}
	const voxelUtils::VertexCorners corners( positions.size(), quads );

	std::vector<Vector3> facing;
	std::vector<uint8_t> feature;
	ClassifyVertices( quadNormals, corners, facing, feature );
	// Past this distance from a feature the ramp no longer limits even the deepest cut
	const float rampReach = cutParams.GetMaxCut() / s_cutRampSlope;
	const std::vector<float> featureDistance = GetFeatureDistances( positions, quads, corners, feature, positionScale, rampReach );
	if( cancel )
	{
		return;
	}
	const std::vector<Vector3> cuts = GetCuts( surfaceCuts, positionScale, positions, facing, feature, featureDistance );
	if( cancel )
	{
		return;
	}
	PlaceCuts( quads, quadNormals, cuts, positions );
}