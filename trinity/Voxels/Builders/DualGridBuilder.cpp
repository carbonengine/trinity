// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "DualGridBuilder.h"
#include <queue>

namespace
{



/**
 * @brief Gathers per-vertex values by source vertex; an empty input (an attribute that was not computed) stays empty.
 * @param values The per-vertex values to gather from.
 * @param sources The source vertex of each output value.
 * @return The gathered values.
 */
template <typename T>
std::vector<T> Gather( const std::vector<T>& values, const std::vector<uint32_t>& sources )
{
	std::vector<T> gathered;
	if( values.empty() )
	{
		return gathered;
	}
	gathered.reserve( sources.size() );
	for( const uint32_t source : sources )
	{
		gathered.push_back( values[source] );
	}
	return gathered;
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

voxelUtils::DualGridBuilder::Int3 DimensionsToInt3( const Tr2VoxelData::Dimensions& dims )
{
	return { int32_t( dims.width ), int32_t( dims.height ), int32_t( dims.depth ) };
}

}

namespace voxelUtils
{

DualGridBuilder::DualGridBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams ) :
	BaseMeshBuilder( std::move( inputSettings ), outputSettings ),
	m_subdivision( subdivision ),
	m_tessellation( tessellation ),
	m_cutParams( cutParams ),
	m_relaxIterations( relaxIterations )
{
}

bool DualGridBuilder::NeedsCurvature( EnumFilter<GeometryComponents> outputComponents )
{
	return outputComponents.HasBit( GeometryComponents::Curvature ) || outputComponents.HasBit( GeometryComponents::SmoothedCurvature );
}

std::vector<Vector3> DualGridBuilder::SplitNormals( std::vector<Vector3>& positions, std::vector<Vector3>& normals, std::vector<float>& curvature, std::vector<float>& smoothedCurvature, std::vector<DataTag>& dataTags, std::vector<uint32_t>& indices )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	auto split = voxelUtils::SplitNormals( positions, normals, indices, s_shadingSplitDegrees, s_minShadingArea );
	if( split.remapping.empty() )
	{
		return split.normals;
	}
	positions = Gather( positions, split.remapping );
	normals = Gather( normals, split.remapping );
	curvature = Gather( curvature, split.remapping );
	smoothedCurvature = Gather( smoothedCurvature, split.remapping );
	dataTags = Gather( dataTags, split.remapping );
	indices.swap( split.indices );
	return split.normals;
}

DualGridBuilder::TriangleMesh DualGridBuilder::Tessellate( const TriangleMesh& mesh, const voxelUtils::MeshEdges& edges, uint32_t factor, const std::atomic<bool>& cancel )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	CCP_ASSERT( factor >= 2 && factor <= Tr2VoxelGeometry::s_maxTessellation );

	const TessellationPattern pattern( factor );
	const uint32_t n = factor;
	const size_t triangleCount = mesh.indices.size() / 3;
	const size_t edgeStart = mesh.positions.size();
	const size_t interiorStart = edgeStart + edges.endpoints.size() * ( n - 1 );
	const size_t vertexCount = interiorStart + triangleCount * pattern.interiorCount;
	CCP_ASSERT( vertexCount <= std::numeric_limits<uint32_t>::max() );

	TriangleMesh out;
	out.indices.resize( mesh.indices.size() * n * n );
	uint32_t* dst = out.indices.data();
	std::array<uint32_t, ( s_maxTessellation + 1 ) * ( s_maxTessellation + 2 ) / 2> slots;
	for( size_t t = 0; t < triangleCount; ++t )
	{
		if( ( t & 4095 ) == 0 && cancel )
		{
			return {};
		}
		for( uint32_t k = 0; k < 3; ++k )
		{
			const uint32_t corner = mesh.indices[t * 3 + k];
			slots[k] = corner;
			const uint32_t edge = edges.triangleEdges[t * 3 + k];
			const uint32_t first = uint32_t( edgeStart + size_t( edge ) * ( n - 1 ) );
			// Edge vertices run from the lower vertex; walk them from this side's first corner
			const bool forward = corner == edges.endpoints[edge][0];
			for( uint32_t s = 1; s < n; ++s )
			{
				slots[3 + k * ( n - 1 ) + s - 1] = first + ( forward ? s : n - s ) - 1;
			}
		}
		const uint32_t interior = uint32_t( interiorStart + t * pattern.interiorCount );
		for( uint32_t m = 0; m < pattern.interiorCount; ++m )
		{
			slots[3 + 3 * ( n - 1 ) + m] = interior + m;
		}
		for( const uint8_t slot : pattern.triangles )
		{
			*dst++ = slots[slot];
		}
	}

	auto keep = []( const auto& value, const auto& ) {
		return value;
	};
	auto normalize = []( const Vector3& value, const Vector3& fallback ) {
		const float lengthSq = Dot( value, value );
		return lengthSq > 1e-12f ? value * ( 1.0f / std::sqrt( lengthSq ) ) : fallback;
	};
	out.positions = TessellateAttribute( mesh.positions, edges, mesh.indices, pattern, vertexCount, keep );
	out.normals = TessellateAttribute( mesh.normals, edges, mesh.indices, pattern, vertexCount, normalize );
	out.shadingNormals = TessellateAttribute( mesh.shadingNormals, edges, mesh.indices, pattern, vertexCount, normalize );
	out.curvature = TessellateAttribute( mesh.curvature, edges, mesh.indices, pattern, vertexCount, keep );
	out.smoothedCurvature = TessellateAttribute( mesh.smoothedCurvature, edges, mesh.indices, pattern, vertexCount, keep );
	out.dataTags = TessellateAttribute( mesh.dataTags, edges, mesh.indices, pattern, vertexCount, keep );
	return out;
}

std::pair<std::vector<float>, std::vector<float>> DualGridBuilder::ComputeCurvature( const std::vector<Vector3>& positions, const std::vector<Vector3>& normals, const voxelUtils::PolygonNeighbors& neighbors, EnumFilter<GeometryComponents> outputComponents )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	std::vector<float> curvature;
	std::vector<float> smoothedCurvature;

	if( NeedsCurvature( outputComponents ) )
	{
		std::vector<voxelUtils::Curvature> curvatures;
		if( outputComponents.HasBit( GeometryComponents::Curvature ) )
		{
			curvatures.push_back( { &curvature, s_curvaturePasses } );
		}
		if( outputComponents.HasBit( GeometryComponents::SmoothedCurvature ) )
		{
			curvatures.push_back( { &smoothedCurvature, s_smoothedCurvaturePasses } );
		}
		voxelUtils::ComputeCurvature( positions, normals, neighbors, curvatures );
	}
	return { std::move( curvature ), std::move( smoothedCurvature ) };
}

void DualGridBuilder::Relax( std::vector<Vector3>& positions, const voxelUtils::PolygonNeighbors& neighbors, const std::atomic<bool>& cancel ) const
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	if( m_relaxIterations == 0 )
	{
		return;
	}

	std::vector<Vector3> moved( positions.size() );
	for( uint32_t iteration = 0; iteration < m_relaxIterations; ++iteration )
	{
		if( cancel )
		{
			return;
		}
		for( size_t i = 0; i < positions.size(); ++i )
		{
			const auto& p = positions[i];
			if( neighbors[i].empty() )
			{
				moved[i] = p;
				continue;
			}
			Vector3 sum = { 0.0, 0.0, 0.0 };
			for( auto neighbor : neighbors[i] )
			{
				sum += positions[neighbor];
			}
			const float count = float( neighbors[i].size() );
			for( int j = 0; j < 3; ++j )
			{
				moved[i][j] = p[j] + s_relaxAlpha * ( sum[j] / count - p[j] );
			}
		}
		positions.swap( moved );
	}
}

float DualGridBuilder::GetDataTag( const Int3& cell, int32_t scale, int32_t fieldScale ) const
{
	const Int3 dims = DimensionsToInt3( m_dimensions );
	Int3 voxel;
	for( int j = 0; j < 3; ++j )
	{
		// Lattice cell c sits at c / scale * fieldScale + ( fieldScale - 1 ) / 2 in grid space; rounded to the nearest voxel
		voxel[j] = std::clamp( fieldScale * ( 2 * cell[j] + scale ) / ( 2 * scale ), 0, dims[j] - 1 );
	}
	const size_t index = size_t( voxel[0] ) + size_t( dims[0] ) * ( size_t( voxel[1] ) + size_t( dims[1] ) * size_t( voxel[2] ) );
	if( m_inputSettings.tags.m_type.type == Tr2VoxelDataType::Boolean )
	{
		return ( m_inputSettings.tags.m_data[index / 8] & ( 1 << ( index % 8 ) ) ) != 0 ? 1.0f : 0.0f;
	}
	const auto value = reinterpret_cast<const int8_t*>( m_inputSettings.tags.m_data )[index];
	return float( std::max( float( value ) / float( std::numeric_limits<int8_t>::max() ), -1.0f ) );
}

DualGridBuilder::TriangleMesh DualGridBuilder::CreateTriangleMesh( std::vector<Vector3>&& positions, std::vector<DataTag>&& dataTags, const std::vector<uint32_t>& quads, const Tr2SurfaceCuts& surfaceCuts, float positionScale, const std::atomic<bool>& cancel )
{
	const bool sampleDataTags = m_outputSettings.components.HasBit( GeometryComponents::DataTags ) && m_inputSettings.HasDataTagChannel();
	if( m_outputSettings.components.HasBit( GeometryComponents::DataTags ) && !sampleDataTags )
	{
		dataTags.assign( positions.size(), {} );
	}
	if( quads.empty() )
	{
		return {};
	}
	// Relax and curvature share the adjacency; surface cuts move vertices but keep the topology
	voxelUtils::PolygonNeighbors neighbors;
	if( m_relaxIterations > 0 || NeedsCurvature( m_outputSettings.components ) )
	{
		neighbors = voxelUtils::PolygonNeighbors( positions.size(), 4, quads );
	}
	Relax( positions, neighbors, cancel );
	if( cancel )
	{
		return {};
	}
	ApplySurfaceCuts( surfaceCuts, m_cutParams, positionScale, positions, quads, cancel );
	if( cancel )
	{
		return {};
	}
	TriangleMesh mesh;
	mesh.positions = std::move( positions );
	mesh.indices = voxelUtils::Triangulate( mesh.positions, quads );
	mesh.normals = voxelUtils::ComputeNormals( mesh.positions, mesh.indices );
	std::tie( mesh.curvature, mesh.smoothedCurvature ) = ComputeCurvature( mesh.positions, mesh.normals, neighbors, m_outputSettings.components );
	if( m_outputSettings.components.HasBit( GeometryComponents::SplitNormals ) )
	{
		mesh.shadingNormals = SplitNormals( mesh.positions, mesh.normals, mesh.curvature, mesh.smoothedCurvature, dataTags, mesh.indices );
	}
	mesh.dataTags = std::move( dataTags );
	return mesh;
}

}