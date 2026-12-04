// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "SimpleBuilder.h"

using namespace voxelUtils;


SimpleBuilder::SimpleBuilder( InputSettings inputSettings, OutputSettings outputSettings ) :
	BaseMeshBuilder( std::move( inputSettings ), outputSettings )
{
}


BaseMeshBuilder::GeneratedMesh SimpleBuilder::CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel )
{
	struct Face
	{
		Tr2VoxelData::Coord neighbor;
		Vector3 normal;
		// Corner offsets within the cell, wound clockwise when viewed from outside (same as Tr2ProceduralCube)
		std::array<Tr2VoxelData::Coord, 4> corners;
	};

	static const std::array<Face, 6> s_faces = { {
		{ { -1, 0, 0 }, { -1.f, 0.f, 0.f }, { { { 0, 0, 0 }, { 0, 1, 0 }, { 0, 1, 1 }, { 0, 0, 1 } } } },
		{ { 1, 0, 0 }, { 1.f, 0.f, 0.f }, { { { 1, 0, 0 }, { 1, 0, 1 }, { 1, 1, 1 }, { 1, 1, 0 } } } },
		{ { 0, -1, 0 }, { 0.f, -1.f, 0.f }, { { { 0, 0, 0 }, { 0, 0, 1 }, { 1, 0, 1 }, { 1, 0, 0 } } } },
		{ { 0, 1, 0 }, { 0.f, 1.f, 0.f }, { { { 0, 1, 0 }, { 1, 1, 0 }, { 1, 1, 1 }, { 0, 1, 1 } } } },
		{ { 0, 0, -1 }, { 0.f, 0.f, -1.f }, { { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 } } } },
		{ { 0, 0, 1 }, { 0.f, 0.f, 1.f }, { { { 0, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 }, { 1, 0, 1 } } } },
	} };

	const auto width = Tr2VoxelData::CoordType( m_dimensions.width );
	const auto height = Tr2VoxelData::CoordType( m_dimensions.height );
	const auto depth = Tr2VoxelData::CoordType( m_dimensions.depth );

	auto& sdf = GetSignedDistanceField( cancel );

	auto isOccupied = [&]( const Tr2VoxelData::Coord& coord ) {
		return sdf.GetValue( coord.x, coord.y, coord.z ) <= 0.f;
	};

	// Vertices are shared between faces only if they have the same grid corner and the same normal (hard edges)
	std::unordered_map<uint64_t, uint32_t> indicesMap;
	TriangleMesh mesh;

	auto addVertex = [&]( const Tr2VoxelData::Coord& corner, size_t faceIndex ) {
		uint64_t cornerIndex = uint64_t( corner.x ) + uint64_t( width + 1 ) * ( uint64_t( corner.y ) + uint64_t( height + 1 ) * uint64_t( corner.z ) );
		auto [iter, inserted] = indicesMap.try_emplace( cornerIndex * s_faces.size() + faceIndex, uint32_t( mesh.positions.size() ) );
		if( inserted )
		{
			Vector3 position = Vector3( float( corner.x ), float( corner.y ), float( corner.z ) );
			mesh.positions.push_back( position );
			mesh.normals.push_back( s_faces[faceIndex].normal );
		}
		return iter->second;
	};

	for( Tr2VoxelData::CoordType z = 0; z < depth; ++z )
	{
		if( cancel )
		{
			return {};
		}
		for( Tr2VoxelData::CoordType y = 0; y < height; ++y )
		{
			for( Tr2VoxelData::CoordType x = 0; x < width; ++x )
			{
				if( !isOccupied( { x, y, z } ) )
				{
					continue;
				}
				for( size_t faceIndex = 0; faceIndex < s_faces.size(); ++faceIndex )
				{
					const Face& face = s_faces[faceIndex];
					if( isOccupied( { x + face.neighbor.x, y + face.neighbor.y, z + face.neighbor.z } ) )
					{
						continue;
					}
					std::array<uint32_t, 4> quad;
					for( size_t i = 0; i < 4; ++i )
					{
						quad[i] = addVertex( { x + face.corners[i].x, y + face.corners[i].y, z + face.corners[i].z }, faceIndex );
					}
					mesh.indices.insert( mesh.indices.end(), { quad[0], quad[2], quad[1], quad[0], quad[3], quad[2] } );
				}
			}
		}
	}

	if( cancel || mesh.positions.empty() || mesh.indices.empty() )
	{
		return {};
	}

	cmf::Span<cmf::VertexElement> decl = CreateVertexDeclaration( allocator );
	cmf::Span<cmf::MeshLod> lods;

	const Vector3 offset = Vector3( float( m_dimensions.width ), float( m_dimensions.height ), float( m_dimensions.depth ) ) * -0.5f;

	if( m_outputSettings.components.HasBit( GeometryComponents::SplitNormals ) )
	{
		mesh.shadingNormals = mesh.normals;
	}
	cmf::Modify( lods, allocator ).emplace_back( AllocateBuffers( allocator, buffers, 1.0f, offset, decl, mesh ) );

	return { lods, decl };
}
