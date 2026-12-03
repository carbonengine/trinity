// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2VoxelGeometry.h"
#include "../Utilities/Vector3d.h"
#include "../Tr2SignedDistanceField.h"
#include "../Tr2SurfaceCuts.h"
#include "../Utilities/VoxelGeometryHelpers.h"
#include <cmf/writer.h>
#include <cmf/bounds.h>
#include <cmf/bufferstreams.h>
#include <numeric>
#include <queue>


namespace
{

bool SameChannelIndex( int32_t a, int32_t b )
{
	return a == b || ( a < 0 && b < 0 );
}

bool IsValidDataTagChannelType( const Tr2VoxelData::PayloadType& type )
{
	return type.elementCount == 1 && ( type.type == Tr2VoxelDataType::Int8 || type.type == Tr2VoxelDataType::Boolean );
}

/**
 * @brief EmptyBuilder is a procedural geometry builder that produces no geometry. It needs to be used when the voxel data is invalid or missing, 
 * as the Tr2ProceduralGeometryProvider needs to always provide a builder, even if it produces no geometry. 
 */
class EmptyBuilder : public Tr2ProceduralGeometryBuilder
{
public:
	bool BuildCmf( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel, cmf::Data& data ) override
	{
		return false;
	}
};

/**
 * @brief Input settings for geometry builders.
 */
struct InputSettings
{
	Tr2VoxelData::PayloadSnapshot shape;
	Tr2SignedDistanceField::LinearTransform shapeTransform;
	Tr2VoxelData::PayloadSnapshot occupancy;
	Tr2VoxelData::PayloadSnapshot tags;

	[[nodiscard]] bool HasShapeChannel() const
	{
		return shape && Tr2SignedDistanceField::IsValidSdfChannelType( shape.m_type );
	}

	[[nodiscard]] bool HasOccupancyChannel() const
	{
		return occupancy && Tr2SignedDistanceField::IsValidOccupancyChannelType( occupancy.m_type );
	}

	[[nodiscard]] bool HasDataTagChannel() const
	{
		return tags && IsValidDataTagChannelType( tags.m_type );
	}

	[[nodiscard]] Tr2VoxelData::Dimensions GetDimensions() const
	{
		if( HasShapeChannel() )
		{
			return shape.m_voxelData->GetDimensions();
		}
		if( HasOccupancyChannel() )
		{
			return occupancy.m_voxelData->GetDimensions();
		}
		return {};
	}
};

/**
 * @brief Represents output configuration options for voxel geometry export.
 */
struct OutputSettings
{
	EnumFilter<Tr2VoxelGeometryComponents> components;
	uint32_t lodLevels = 1;
	bool packedTangents = false;
};

/**
 * @brief VoxelBuilder is a base class for procedural geometry builders that generates geometry from voxel data.
 */
class VoxelBuilder : public Tr2ProceduralGeometryBuilder
{
public:
	VoxelBuilder( InputSettings inputSettings, OutputSettings outputSettings ) :
		m_inputSettings( std::move( inputSettings ) ),
		m_outputSettings( std::move( outputSettings ) ),
		m_dimensions( m_inputSettings.GetDimensions() )
	{
	}

	bool BuildCmf( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel, cmf::Data& data ) override
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		if( cancel )
		{
			return false;
		}

		auto [lods, decl] = CreateBuffers( allocator, buffers, cancel );
		if( cancel || lods.empty() )
		{
			return false;
		}

		cmf::MeshArea area = {};
		area.name = allocator.AllocateString( "VoxelDataArea" );

		cmf::Mesh mesh = {};
		mesh.name = allocator.AllocateString( "VoxelData" );
		mesh.decl = decl;
		mesh.lods = lods;
		cmf::Modify( mesh.areas, allocator ).emplace_back( area );
		mesh.topology = cmf::MeshTopology::TriangleList;

		mesh.bounds = cmf::CalculateBounds( mesh, buffers );
		mesh.areas[0].bounds = mesh.bounds;

		data = {};
		cmf::Modify( data.meshes, allocator ).emplace_back( mesh );

		return true;
	}

protected:
	/**
	 * @brief Data extracted from the tag voxel channel, containing voxel values for solid and empty neighboring voxels.
	 */
	struct DataTag
	{
		float solid = {};
		float empty = {};

		DataTag operator*( float weight ) const
		{
			return { solid * weight, empty * weight };
		}
		DataTag operator+( const DataTag& other ) const
		{
			return { solid + other.solid, empty + other.empty };
		}
	};

	/**
	 * @brief Returns the cached signed distance field, creating it on first use from available shape and/or occupancy channels.
	 * The signed distance field is created from the explicit shape channel, or from the occupancy channel, or from a combination of both, 
	 * depending on which channels are available. If both channels are available, the resulting signed distance field is an intersection of the two.
	 * @param cancel A cancellation flag checked by signed-distance-field construction routines to allow early termination.
	 * @return A reference to the internally stored `Tr2SignedDistanceField` instance.
	 */
	Tr2SignedDistanceField& GetSignedDistanceField( const std::atomic<bool>& cancel )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		if( m_signedDistanceField )
		{
			return *m_signedDistanceField;
		}
		if( m_inputSettings.HasShapeChannel() )
		{
			m_signedDistanceField = std::make_unique<Tr2SignedDistanceField>( m_inputSettings.shape, m_inputSettings.shapeTransform, cancel );

			if( m_inputSettings.HasOccupancyChannel() )
			{
				Tr2SignedDistanceField occupancySdf( m_inputSettings.occupancy, cancel );
				m_signedDistanceField->Max( occupancySdf );
			}
		}
		else
		{
			m_signedDistanceField = std::make_unique<Tr2SignedDistanceField>( m_inputSettings.occupancy, cancel );
		}
		return *m_signedDistanceField;
	}

	/**
	 * @brief Result type of the `CreateBuffers` method, containing vertex and index buffer views, vertex declaration, and the bounds of the generated vertices.
	 */
	struct GeneratedMesh
	{
		cmf::Span<cmf::MeshLod> lods;
		cmf::Span<cmf::VertexElement> decl;
	};

	/**
	 * @brief Creates mesh data for the generated geometry, including vertex and index buffers, vertex declaration, and the bounds of the generated vertices.
	 * @param allocator The memory allocator to use for buffer allocations.
	 * @param buffers The buffer manager to use for managing buffer lifetimes.
	 * @param cancel A cancellation flag checked by buffer creation routines to allow early termination.
	 * @return A `GeneratedMesh` containing the created vertex and index buffer views, vertex declaration, and the bounds of the generated vertices.
	 */
	virtual GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) = 0;

	cmf::Span<cmf::VertexElement> CreateVertexDeclaration( cmf::MemoryAllocator& allocator ) const
	{
		cmf::Span<cmf::VertexElement> decl;
		uint32_t offset = 0;
		// Appends a float element and returns its index in decl
		auto addElement = [&]( cmf::Usage usage, uint8_t usageIndex, cmf::ElementType type, uint8_t componentCount ) {
			cmf::Modify( decl, allocator ).emplace_back( usage, usageIndex, type, componentCount, offset );
			offset += cmf::GetVertexElementSize( decl[decl.size() - 1] );
			return decl.size() - 1;
		};
		addElement( cmf::Usage::Position, 0, cmf::ElementType::Float32, 3 );
		if( m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::SmoothNormals ) )
		{
			addElement( m_outputSettings.packedTangents ? cmf::Usage::PackedTangent : cmf::Usage::Normal, 0, cmf::ElementType::Float16, 4 );
		}
		if( m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::SplitNormals ) )
		{
			addElement( m_outputSettings.packedTangents ? cmf::Usage::PackedTangent : cmf::Usage::Normal, 1, cmf::ElementType::Float16, 4 );
		}

		const auto hasExtraData = m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::Curvature ) ||
			m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::SmoothedCurvature ) ||
			m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::DataTags );
		if( hasExtraData )
		{
			addElement( cmf::Usage::TexCoord, 0, cmf::ElementType::Int8Norm, 4 );
		}
		return decl;
	}
	/**
	 * @brief Helper function that assembles the generated mesh based on enabled output components and available inputs. 
	 * @param allocator Allocator used to build and store the vertex declaration metadata.
	 * @param buffers Buffer manager used to allocate and access vertex and index buffers.
	 * @param positions Per-vertex position data used to populate the position stream (with origin/center offset applied).
	 * @param normals Per-vertex smooth normals, written when smooth normals are enabled.
	 * @param shadingNormals Per-vertex split/shading normals, written when split normals are enabled.
	 * @param curvature Per-vertex curvature values, written to extra packed data when curvature output is enabled.
	 * @param smoothedCurvature Per-vertex smoothed curvature values, written to extra packed data when enabled.
	 * @param dataTags Per-vertex tag pair values (solid/empty), written to extra packed data when enabled.
	 * @param indices Triangle index data copied into the allocated index buffer.
	 * @return A GeneratedMesh containing the allocated vertex buffer view, index buffer view, and the constructed vertex declaration.
	 */
	cmf::MeshLod AllocateBuffers(
		cmf::MemoryAllocator& allocator,
		cmf::BufferManager& buffers,
		float scale,
		const Vector3& offset,
		const cmf::Span<cmf::VertexElement>& decl,
		const std::vector<Vector3>& positions,
		const std::vector<Vector3>& normals,
		const std::vector<Vector3>& shadingNormals,
		const std::vector<float>& curvature,
		const std::vector<float>& smoothedCurvature,
		const std::vector<DataTag>& dataTags,
		const std::vector<uint32_t>& indices ) const
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		const auto vertexStride = std::accumulate( decl.begin(), decl.end(), 0u, []( uint32_t size, const cmf::VertexElement& element ) {
			return std::max( size, element.offset + cmf::GetVertexElementSize( element ) );
		} );
		const auto positionElement = cmf::FindElement( decl, cmf::Usage::Position, 0 );
		const auto normalElement = cmf::FindElement( decl, m_outputSettings.packedTangents ? cmf::Usage::PackedTangent : cmf::Usage::Normal, 0 );
		const auto shadingNormalElement = cmf::FindElement( decl, m_outputSettings.packedTangents ? cmf::Usage::PackedTangent : cmf::Usage::Normal, 1 );
		const auto extraElement = cmf::FindElement( decl, cmf::Usage::TexCoord, 0 );

		// Allocate vertex buffer
		cmf::BufferView vbView = buffers.AllocateBuffer(
			nullptr,
			uint32_t( positions.size() * vertexStride ),
			vertexStride );
		// The elements have the layout CreateVertexDeclaration gives them, so the vertices are written directly rather than
		// through cmf::BufferElementStream, which converts every scalar through a function pointer.
		CCP_ASSERT( positionElement && positionElement->type == cmf::ElementType::Float32 && positionElement->elementCount == 3 );
		CCP_ASSERT( !normalElement || ( normalElement->type == cmf::ElementType::Float16 && normalElement->elementCount == 4 ) );
		CCP_ASSERT( !shadingNormalElement || ( shadingNormalElement->type == cmf::ElementType::Float16 && shadingNormalElement->elementCount == 4 ) );
		CCP_ASSERT( !extraElement || ( extraElement->type == cmf::ElementType::Int8Norm && extraElement->elementCount == 4 ) );
		const bool packedTangents = m_outputSettings.packedTangents;
		const bool writeCurvature = m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::Curvature ) && !curvature.empty();
		const bool writeSmoothedCurvature = m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::SmoothedCurvature ) && !smoothedCurvature.empty();
		const bool writeDataTags = m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::DataTags ) && !dataTags.empty();

		auto writeNormal = []( uint8_t* dest, const Vector3& n ) {
			const DirectX::PackedVector::HALF halves[3] = {
				DirectX::PackedVector::XMConvertFloatToHalf( n.x ),
				DirectX::PackedVector::XMConvertFloatToHalf( n.y ),
				DirectX::PackedVector::XMConvertFloatToHalf( n.z ),
			};
			std::memcpy( dest, halves, sizeof( halves ) );
		};
		auto toInt8Norm = []( float value ) {
			return int8_t( std::round( std::clamp( value, -1.0f, 1.0f ) * 127.0f ) );
		};

		uint8_t* vertex = static_cast<uint8_t*>( buffers.GetData( vbView ) );
		for( size_t i = 0; i < positions.size(); ++i, vertex += vertexStride )
		{
			const Vector3 position = positions[i] * scale + offset;
			std::memcpy( vertex + positionElement->offset, &position, sizeof( Vector3 ) );
			if( normalElement && !packedTangents )
			{
				writeNormal( vertex + normalElement->offset, normals[i] );
			}
			if( shadingNormalElement && !packedTangents )
			{
				writeNormal( vertex + shadingNormalElement->offset, shadingNormals[i] );
			}
			if( extraElement )
			{
				int8_t* extra = reinterpret_cast<int8_t*>( vertex + extraElement->offset );
				extra[0] = toInt8Norm( writeCurvature ? curvature[i] : 0.0f );
				extra[1] = toInt8Norm( writeSmoothedCurvature ? smoothedCurvature[i] : 0.0f );
				extra[2] = toInt8Norm( writeDataTags ? dataTags[i].solid : 0.0f );
				extra[3] = toInt8Norm( writeDataTags ? dataTags[i].empty : 0.0f );
			}
		}

		// Packed tangents stay on the stream: the packing is discontinuous, so recompiling the tangent frame elsewhere can
		// move its last bits under /fp:fast and visibly change the output
		auto populatePackedTangents = [&]( const std::vector<Vector3>& normalsToPopulate, const cmf::VertexElement* elementIndex ) {
			cmf::BufferElementStream<Vector4> normalStream( *elementIndex, vbView, buffers );
			for( uint32_t i = 0; i < uint32_t( normalsToPopulate.size() ); ++i )
			{
				const Vector3& n = normalsToPopulate[i];
				auto tangent = std::abs( n.x ) < 0.999f ? Vector3( 1.0f, 0.0f, 0.0f ) : Vector3( 0.0f, 1.0f, 0.0f );
				const auto bitangent = Normalize( Cross( tangent, n ) );
				tangent = Normalize( Cross( n, bitangent ) );
				const Vector4 packedTangent = cmf::PackTangents( cmf::TangentCompression::PackedTangent, n, tangent, bitangent );
				normalStream.set( i, packedTangent );
			}
		};
		if( packedTangents && normalElement )
		{
			populatePackedTangents( normals, normalElement );
		}
		if( packedTangents && shadingNormalElement )
		{
			populatePackedTangents( shadingNormals, shadingNormalElement );
		}

		// Allocate index buffer
		cmf::BufferView ibView;
		if( positions.size() <= std::numeric_limits<uint16_t>::max() )
		{
			const uint32_t indexStride = sizeof( uint16_t );
			ibView = buffers.AllocateBuffer(
				nullptr,
				uint32_t( indices.size() * indexStride ),
				indexStride );
			std::copy( indices.begin(), indices.end(), reinterpret_cast<uint16_t*>( buffers.GetData( ibView ) ) );
		}
		else
		{
			const uint32_t indexStride = sizeof( uint32_t );
			ibView = buffers.AllocateBuffer(
				indices.data(),
				uint32_t( indices.size() * indexStride ),
				indexStride );
		}
		cmf::MeshLod lod = {};
		lod.ib = ibView;
		lod.vb = vbView;
		cmf::Modify( lod.areas, allocator ).emplace_back( cmf::LodMeshArea{ 0, uint32_t( indices.size() / 3 ) } );
		return lod;
	}

	const InputSettings m_inputSettings;
	const OutputSettings m_outputSettings;
	const Tr2VoxelData::Dimensions m_dimensions;
	std::unique_ptr<Tr2SignedDistanceField> m_signedDistanceField;
};

/**
 * @brief SimpleBuilder generates geometry from voxel data using a straightforward approach, treating each occupied voxel as a cube.
 * Can be useful for debugging or for simple voxel representations, but does not produce smooth surfaces.
 */
class SimpleBuilder : public VoxelBuilder
{
public:
	SimpleBuilder( InputSettings inputSettings, OutputSettings outputSettings ) :
		VoxelBuilder( std::move( inputSettings ), outputSettings )
	{
	}

protected:
	GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) override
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
		std::vector<uint32_t> indices;
		std::vector<Vector3> vertices;
		std::vector<Vector3> normals;

		auto addVertex = [&]( const Tr2VoxelData::Coord& corner, size_t faceIndex ) {
			uint64_t cornerIndex = uint64_t( corner.x ) + uint64_t( width + 1 ) * ( uint64_t( corner.y ) + uint64_t( height + 1 ) * uint64_t( corner.z ) );
			auto [iter, inserted] = indicesMap.try_emplace( cornerIndex * s_faces.size() + faceIndex, uint32_t( vertices.size() ) );
			if( inserted )
			{
				Vector3 position = Vector3( float( corner.x ), float( corner.y ), float( corner.z ) );
				vertices.push_back( position );
				normals.push_back( s_faces[faceIndex].normal );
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
						indices.insert( indices.end(), { quad[0], quad[2], quad[1], quad[0], quad[3], quad[2] } );
					}
				}
			}
		}

		if( cancel || vertices.empty() || indices.empty() )
		{
			return {};
		}

		cmf::Span<cmf::VertexElement> decl = CreateVertexDeclaration( allocator );
		cmf::Span<cmf::MeshLod> lods;

		const Vector3 offset = Vector3( float( m_dimensions.width ), float( m_dimensions.height ), float( m_dimensions.depth ) ) * -0.5f;

		cmf::Modify( lods, allocator ).emplace_back( AllocateBuffers( allocator, buffers, 1.0f, offset, decl, vertices, normals, normals, {}, {}, {}, indices ) );

		return { lods, decl };
	}
};


/**
 * @brief Common ground of the dual methods. Cell centers sit at integer lattice coordinates, a dual vertex lives in every 2x2x2
 * block of cells with mixed occupancy, and every occupancy sign-change edge emits the quad joining the four blocks sharing
 * it. Cells outside the grid read as empty, so the surface closes at the grid boundary. m_subdivision > 1 runs the
 * construction on a lattice subdivided k-fold whose field is the trilinear interpolation of the SDF. Derived builders
 * decide where the dual vertex goes.
 */
class DualGridBuilder : public VoxelBuilder
{
public:
	DualGridBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams ) :
		VoxelBuilder( std::move( inputSettings ), outputSettings ),
		m_subdivision( subdivision ),
		m_tessellation( tessellation ),
		m_cutParams( cutParams ),
		m_relaxIterations( relaxIterations )
	{
	}

protected:
	using Int3 = std::array<int32_t, 3>;

	static bool NeedsCurvature( EnumFilter<Tr2VoxelGeometryComponents> outputComponents )
	{
		return outputComponents.HasBit( Tr2VoxelGeometryComponents::Curvature ) || outputComponents.HasBit( Tr2VoxelGeometryComponents::SmoothedCurvature );
	}

	static constexpr float s_roamMargin = 0.015; // dual vertex clamp cube inset, keeps neighboring vertices apart

	// (u, v) per axis, right-handed: u x v = +axis
	static constexpr std::array<std::array<int, 2>, 3> s_axisUV = { { { 1, 2 }, { 2, 0 }, { 0, 1 } } };

	/**
	 * @brief One of the 12 edges of a block's 2x2x2 cell cube: its low and high corners relative to the block's minimum cell.
	 */
	struct BlockEdge
	{
		int32_t axis;
		Int3 lo;
		Int3 hi;
		int32_t loCorner; // lo and hi as SparseGrid::BlockCells corner indices
		int32_t hiCorner;
	};

	// The block's edges ordered by axis, then du, then dv over that axis's (u, v). A constant table keeps the corners out of
	// runtime-indexed stack stores, whose reloads cannot be store-forwarded and stall every edge
	static constexpr std::array<BlockEdge, 12> s_blockEdges = [] {
		std::array<BlockEdge, 12> edges = {};
		size_t e = 0;
		for( int32_t axis = 0; axis < 3; ++axis )
		{
			for( int32_t du = 0; du < 2; ++du )
			{
				for( int32_t dv = 0; dv < 2; ++dv )
				{
					BlockEdge& edge = edges[e++];
					edge.axis = axis;
					edge.lo = { 0, 0, 0 };
					edge.lo[s_axisUV[axis][0]] = du;
					edge.lo[s_axisUV[axis][1]] = dv;
					edge.hi = edge.lo;
					edge.hi[axis] = 1;
					edge.loCorner = edge.lo[0] + 2 * edge.lo[1] + 4 * edge.lo[2];
					edge.hiCorner = edge.loCorner + ( 1 << axis );
				}
			}
		}
		return edges;
	}();


	static Int3 DimensionsToInt3( const Tr2VoxelData::Dimensions& dims )
	{
		return { int32_t( dims.width ), int32_t( dims.height ), int32_t( dims.depth ) };
	}

	/**
	 * @brief Creates the sparse grid over the field subdivided scale-fold, whose field is the trilinear interpolation of the SDF.
	 * Cells are only filled in band bricks: the bricks whose corner samples are mixed and their Chebyshev-1 neighbours, which is
	 * where every sign change and every crossing partner lives.
	 * @param field The signed distance field to subdivide.
	 * @param scale The subdivision scale factor; each grid cell becomes a brick of scale^3 lattice cells.
	 * @param withGradients Also cache the sample gradients at the band bricks' corners, which SparseGrid::GetGradient interpolates
	 * (Tr2SignedDistanceField::SampleGradient at the cell). Ignored at scale 1, where the sample gradients are read directly.
	 * @param cancel An atomic boolean flag that can be used to cancel the operation.
	 * @return The sparse grid.
	 */
	static SparseGrid CreateSparseGrid( const Tr2SignedDistanceField& field, int32_t scale, bool withGradients, const std::atomic<bool>& cancel )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		return SparseGrid( field, scale, withGradients, cancel );
	}

	// The four blocks sharing an edge, as (u, v) offsets of their minimum cells from the edge's low cell, counter-clockwise seen
	// from +axis
	static constexpr std::array<std::array<int32_t, 2>, 4> s_quadUV = { { { -1, -1 }, { 0, -1 }, { 0, 0 }, { -1, 0 } } };

	/**
	 * @brief The dual vertices of the blocks, each created on first use. A block's vertex index is stored at its minimum cell's
	 * place in the cell data of the grid. A block next to a crossing always has that cell in a band brick; the map is a fallback
	 * that keeps the sweep whole if one does not.
	 */
	template <typename GetDualVertex, typename AddVertexData>
	class DualVertices
	{
	public:
		DualVertices( const SparseGrid& grid, GetDualVertex& getDualVertex, AddVertexData& addVertexData, std::vector<Vector3>& positions ) :
			m_grid( grid ),
			m_getDualVertex( getDualVertex ),
			m_addVertexData( addVertexData ),
			m_positions( positions ),
			m_slotVertices( grid.m_bandBricks.size() * grid.m_cellsPerBrick, s_none )
		{
		}

		/**
		 * @brief The index of a block's dual vertex. A new vertex is placed by getDualVertex and given the solid and empty cells
		 * of the crossing edge that asked for it.
		 */
		uint32_t Get( const Int3& block, const Int3& solidCell, const Int3& emptyCell )
		{
			size_t brick;
			size_t cell;
			m_grid.Locate( block, brick, cell );
			const uint32_t slot = m_grid.m_brickSlots[brick];
			uint32_t& vertex = slot != SparseGrid::s_noSlot ? m_slotVertices[size_t( slot ) * m_grid.m_cellsPerBrick + cell] :
															  m_otherVertices.try_emplace( brick * m_grid.m_cellsPerBrick + cell, s_none ).first->second;
			if( vertex == s_none )
			{
				vertex = uint32_t( m_positions.size() );
				m_positions.push_back( m_getDualVertex( block ) );
				m_addVertexData( solidCell, emptyCell );
			}
			return vertex;
		}

	private:
		static constexpr uint32_t s_none = std::numeric_limits<uint32_t>::max();

		const SparseGrid& m_grid;
		GetDualVertex& m_getDualVertex;
		AddVertexData& m_addVertexData;
		std::vector<Vector3>& m_positions;
		std::vector<uint32_t> m_slotVertices; // per cell of a slot, the vertex of the block with that minimum cell
		std::unordered_map<size_t, uint32_t> m_otherVertices; // keyed by brick index * cells per brick + cell index
	};

	/**
	 * @brief Emits a quad for every occupancy sign change, as 4 indices into shared dual vertices (one per block, placed by
	 * getDualVertex), wound counter-clockwise seen from the empty side.
	 * @tparam GetDualVertex The callable type used to compute a vertex position from a block coordinate.
	 * @tparam AddVertexData The callable type used to record per-vertex data of a newly created vertex.
	 * @param grid The sparse grid whose band bricks are scanned for surface crossings.
	 * @param cancel An atomic cancellation flag; if set during processing, the function stops early and returns.
	 * @param getDualVertex A callable that takes a block coordinate and returns the corresponding dual vertex position.
	 * @param addVertexData A callable invoked once per new dual vertex with the solid and empty lattice cells of the sign change edge that created it.
	 * @param positions Output vertex-position array. New dual vertices are appended as needed and indexed by generated quads.
	 * @param quads Output index array for quads. For each emitted face, four vertex indices are appended in winding order.
	 */
	template <typename GetDualVertex, typename AddVertexData>
	static void Sweep( const SparseGrid& grid, const std::atomic<bool>& cancel, GetDualVertex getDualVertex, AddVertexData addVertexData, std::vector<Vector3>& positions, std::vector<uint32_t>& quads )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		DualVertices<GetDualVertex, AddVertexData> vertices( grid, getDualVertex, addVertexData, positions );
		SweepAxis<0>( grid, cancel, vertices, quads );
		SweepAxis<1>( grid, cancel, vertices, quads );
		SweepAxis<2>( grid, cancel, vertices, quads );
	}

	/**
	 * @brief Emits the quads of the sign changes on the edges along one axis (see Sweep). Each edge joins a low cell to its
	 * +Axis neighbour, the high cell. Low cells are visited row by row (cells sharing y and z), and within a row only in band
	 * bricks, since every sign change has its low cell in one.
	 * @tparam Axis The axis of the edges: 0 = x, 1 = y, 2 = z.
	 */
	template <int Axis, typename Vertices>
	static void SweepAxis( const SparseGrid& grid, const std::atomic<bool>& cancel, Vertices& vertices, std::vector<uint32_t>& quads )
	{
		const Int3& latticeDims = grid.m_latticeDims;
		const int32_t scale = grid.m_scale;
		const uint8_t* cellOccupancy = grid.m_cellOccupancy.data();
		// Cell data index step from a cell to its +Axis neighbour in the same brick
		const size_t axisStride = grid.m_cellStrides[Axis];
		// Low cells start at -1 along Axis, so the ring cell below the lattice gives the faces on its low boundary. Along the
		// other axes they start at 0: a row of ring cells is all empty, so none of its edges cross
		Int3 firstCell = { 0, 0, 0 };
		firstCell[Axis] = -1;

		for( int32_t z = firstCell[2]; z < latticeDims[2]; ++z )
		{
			if( cancel )
			{
				return;
			}
			const int32_t brickZ = grid.GetBrickCoord( z );
			const int32_t localZ = z - brickZ * scale;
			for( int32_t y = firstCell[1]; y < latticeDims[1]; ++y )
			{
				const int32_t brickY = grid.GetBrickCoord( y );
				const int32_t localY = y - brickY * scale;
				// Band bricks come in ascending x, so quads are emitted in lattice order
				const auto [first, last] = grid.GetBandRow( brickY, brickZ );
				for( auto bandBrick = first; bandBrick != last; ++bandBrick )
				{
					// The row's low cells within this brick, clipped to firstCell[0]..latticeDims[0]-1
					const int32_t brickFirstX = bandBrick->x * scale;
					int32_t xBegin = std::max( brickFirstX, firstCell[0] );
					const int32_t xEnd = std::min( brickFirstX + scale, latticeDims[0] );
					if( xBegin >= xEnd )
					{
						continue;
					}
					const size_t brickIndex = grid.GetBrickIndex( bandBrick->x, brickY, brickZ );
					// The brick across this brick's +Axis face, holding the high cells of the edges leaving its last layer
					const size_t nextBrickIndex = brickIndex + grid.m_brickStrides[Axis];

					// Most band bricks are only there because of the band's dilation, and are uniform. A uniform brick has no sign
					// changes inside, so only the edges from its last layer along Axis into the next brick can cross, and none of
					// them when the next brick is uniform the same way
					uint8_t brickOccupancy;
					if( grid.GetUniformOccupancy( brickIndex, brickOccupancy ) )
					{
						if constexpr( Axis != 0 )
						{
							// The whole row lies in one layer along y or z; skip it unless that is the last layer
							if( ( Axis == 1 ? localY : localZ ) != scale - 1 )
							{
								continue;
							}
						}
						uint8_t nextBrickOccupancy;
						if( grid.GetUniformOccupancy( nextBrickIndex, nextBrickOccupancy ) && nextBrickOccupancy == brickOccupancy )
						{
							continue;
						}
						if constexpr( Axis == 0 )
						{
							// Along x the last layer is the row's last cell in the brick
							xBegin = brickFirstX + scale - 1;
						}
					}

					// Cell data index of the brick's first cell, and of the row's first cell in the brick
					const size_t slotStart = size_t( bandBrick->slot ) * grid.m_cellsPerBrick;
					const size_t rowStart = slotStart + grid.m_cellStrides[1] * size_t( localY ) + grid.m_cellStrides[2] * size_t( localZ );

					// A high cell is usually the low cell's neighbour in the same brick. For a low cell on the brick's last layer, it
					// is on the next brick's first layer instead: in the next brick's slot at the same local offset less
					// ( scale - 1 ) along Axis, or of the next brick's uniform occupancy when it has no slot. nextSlotOffset is the
					// cell data index step between the two; it may wrap, as unsigned arithmetic does, and is only used when the
					// next brick has a slot
					const uint32_t nextSlot = grid.m_brickSlots[nextBrickIndex];
					const size_t nextSlotOffset = size_t( nextSlot ) * grid.m_cellsPerBrick - slotStart - axisStride * size_t( scale - 1 );
					const uint8_t nextBrickSolid = grid.m_brickSolid[nextBrickIndex];
					const auto getHighOccupancy = [&]( size_t lowCellIndex, int32_t lowLocalAlongAxis ) -> uint8_t {
						if( lowLocalAlongAxis + 1 < scale )
						{
							return cellOccupancy[lowCellIndex + axisStride];
						}
						return nextSlot != SparseGrid::s_noSlot ? cellOccupancy[lowCellIndex + nextSlotOffset] : nextBrickSolid;
					};

					for( int32_t x = xBegin; x < xEnd; ++x )
					{
						const int32_t localX = x - brickFirstX;
						const size_t lowCellIndex = rowStart + size_t( localX );
						const uint8_t lowOccupancy = cellOccupancy[lowCellIndex];
						const uint8_t highOccupancy = getHighOccupancy( lowCellIndex, Axis == 0 ? localX : Axis == 1 ? localY :
																												   localZ );
						if( lowOccupancy != highOccupancy )
						{
							EmitQuad<Axis>( { x, y, z }, lowOccupancy != 0, vertices, quads );
						}
					}
				}
			}
		}
	}

	/**
	 * @brief Emits the quad of a sign change on the edge from lowCell to its +Axis neighbour: the dual vertices of the four
	 * blocks sharing the edge, wound counter-clockwise seen from the empty side.
	 */
	template <int Axis, typename Vertices>
	static void EmitQuad( const Int3& lowCell, bool lowSolid, Vertices& vertices, std::vector<uint32_t>& quads )
	{
		constexpr int u = s_axisUV[Axis][0];
		constexpr int v = s_axisUV[Axis][1];
		Int3 highCell = lowCell;
		++highCell[Axis];
		const Int3& solidCell = lowSolid ? lowCell : highCell;
		const Int3& emptyCell = lowSolid ? highCell : lowCell;
		std::array<uint32_t, 4> quad;
		for( size_t i = 0; i < 4; ++i )
		{
			Int3 block = lowCell;
			block[u] += s_quadUV[i][0];
			block[v] += s_quadUV[i][1];
			quad[i] = vertices.Get( block, solidCell, emptyCell );
		}
		if( !lowSolid )
		{
			// The low cell is the empty side, so the quad faces -Axis
			std::reverse( quad.begin(), quad.end() );
		}
		quads.insert( quads.end(), quad.begin(), quad.end() );
	}

	/**
	 * @brief Applies signed-distance-based surface cut offsets to mesh vertex positions, limits cuts near geometric features, and iteratively reduces cuts to avoid quad flips.
	 * Only smooth vertices are cut: a vertex whose quads spread wider than s_featureCos sits on a real edge and stays, and the cut ramps in from such
	 * vertices at s_cutRampSlope so no edge stands proud as a fin. A quad the cuts turn over has its most cut corner
	 * lowered a step down s_cutFractions, for up to s_unfoldRounds rounds, after which its corners go uncut.
	 * @param surfaceCuts The cuts of the full resolution field, shared by every LOD so their cuts line up.
	 * @param positionScale Grid cells per position unit; positions p sit at p * positionScale + ( positionScale - 1 ) / 2 in grid space.
	 * @param positions The mesh vertex positions. Input positions are analyzed and then updated in place with the computed cuts.
	 * @param quads Quad index buffer (4 indices per quad) defining mesh connectivity used for normals, feature detection, and neighborhood traversal.
	 * @param cancel Cancellation flag checked at key stages; if set, the function exits early without further processing.
	 */
	void ApplySurfaceCuts( const Tr2SurfaceCuts& surfaceCuts, float positionScale, std::vector<Vector3>& positions, const std::vector<uint32_t>& quads, const std::atomic<bool>& cancel ) const
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		if( !m_cutParams.IsEnabled() || quads.empty() )
		{
			return;
		}
		// Normals of the uncut quads, which the cuts must not turn over
		std::vector<Vector3> quadNormals( quads.size() / 4 );
		for( size_t q = 0; q < quadNormals.size(); ++q )
		{
			quadNormals[q] = GetQuadNormal( positions, quads, q );
		}
		const VertexCorners corners( positions.size(), quads );

		std::vector<Vector3> facing;
		std::vector<uint8_t> feature;
		ClassifyVertices( quadNormals, corners, facing, feature );
		// Past this distance from a feature the ramp no longer limits even the deepest cut
		const float rampReach = m_cutParams.GetMaxCut() / s_cutRampSlope;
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

	/**
	 * @brief Finds each vertex's facing, the normalized sum of its quads' normals (area-weighted, as quad normals are), and
	 * whether it is a feature: a vertex where two of its quads part wider than s_featureCos, or whose facing is degenerate.
	 * @param quadNormals Per quad, its unnormalized normal (GetQuadNormal).
	 * @param corners The quad corners of each vertex.
	 * @param facing Output: per vertex, its unit facing, or zero where it is degenerate.
	 * @param feature Output: per vertex, 1 when it is a feature.
	 */
	static void ClassifyVertices( const std::vector<Vector3>& quadNormals, const VertexCorners& corners, std::vector<Vector3>& facing, std::vector<uint8_t>& feature )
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
	static std::vector<float> GetFeatureDistances( const std::vector<Vector3>& positions, const std::vector<uint32_t>& quads, const VertexCorners& corners, const std::vector<uint8_t>& feature, float positionScale, float maxDistance )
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
	static std::vector<Vector3> GetCuts( const Tr2SurfaceCuts& surfaceCuts, float positionScale, const std::vector<Vector3>& positions, const std::vector<Vector3>& facing, const std::vector<uint8_t>& feature, const std::vector<float>& featureDistance )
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
	static void PlaceCuts( const std::vector<uint32_t>& quads, const std::vector<Vector3>& quadNormals, const std::vector<Vector3>& cuts, std::vector<Vector3>& positions )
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

	/**
	 * @brief Shading normals with hard edges. The triangles around a vertex fall into fans, joined across the edges they share
	 * where the two fold less than s_shadingSplitDegrees, and every fan gets its own copy of the vertex shaded with the
	 * fan's area-weighted normal; every copy keeps the smooth normal for displacement. Triangles under s_minShadingArea
	 * (grid cell units) have unreliable normals, so they never split: they join every fan they share an edge with, and a
	 * vertex they join into a single fan shades with its smooth normal. Returns the shading normals, with positions,
	 * normals, curvatures, data tags and indices rewritten to the split vertices. Curvatures and data tags that were not
	 * computed are empty and stay so.
	 */
	static std::vector<Vector3> SplitNormals( std::vector<Vector3>& positions, std::vector<Vector3>& normals, std::vector<float>& curvature, std::vector<float>& smoothedCurvature, std::vector<DataTag>& dataTags, std::vector<uint32_t>& indices )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );

		auto split = ::SplitNormals( positions, normals, indices, s_shadingSplitDegrees, s_minShadingArea );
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

	/**
	 * @brief Gathers per-vertex values by source vertex; an empty input (an attribute that was not computed) stays empty.
	 * @param values The per-vertex values to gather from.
	 * @param sources The source vertex of each output value.
	 * @return The gathered values.
	 */
	template <typename T>
	static std::vector<T> Gather( const std::vector<T>& values, const std::vector<uint32_t>& sources )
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
	 * @brief A finished triangle mesh with its per-vertex attributes. Attributes that were not computed are empty.
	 */
	struct TriangleMesh
	{
		std::vector<Vector3> positions;
		std::vector<Vector3> normals;
		std::vector<Vector3> shadingNormals;
		std::vector<float> curvature;
		std::vector<float> smoothedCurvature;
		std::vector<DataTag> dataTags;
		std::vector<uint32_t> indices;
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
	static MeshEdges FindEdges( const std::vector<uint32_t>& indices, size_t vertexCount )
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

	/**
	 * @brief The layout shared by every triangle tessellated factor-fold. A triangle's vertices are numbered by slot: its 3
	 * corners, then factor - 1 vertices along each side k stepping away from corner k, then the interior vertices. Grid point
	 * ( i, j ) sits at barycentric weights ( ( factor - i - j ) / factor, i / factor, j / factor ) of the corners.
	 */
	struct TessellationPattern
	{
		explicit TessellationPattern( uint32_t n ) :
			factor( n ),
			interiorCount( ( n - 1 ) * ( n - 2 ) / 2 )
		{
			const float invN = 1.0f / float( n );
			for( uint32_t s = 0; s <= n; ++s )
			{
				edgeWeights[s] = float( s ) * invN;
			}

			const uint8_t interiorStart = uint8_t( 3 + 3 * ( n - 1 ) );
			auto slot = [&]( uint32_t i, uint32_t j ) -> uint8_t {
				if( j == 0 )
				{
					return uint8_t( i == 0 ? 0 : i == n ? 1 : 3 + ( i - 1 ) ); // side 0, a to b
				}
				if( i == 0 )
				{
					return uint8_t( j == n ? 2 : 3 + 2 * ( n - 1 ) + ( n - j - 1 ) ); // side 2, c to a
				}
				if( i + j == n )
				{
					return uint8_t( 3 + ( n - 1 ) + ( j - 1 ) ); // side 1, b to c
				}
				// Interior points are numbered row by row, rows j = 1.. holding i = 1..n - j - 1
				return uint8_t( interiorStart + ( j - 1 ) * ( n - 2 ) - ( j - 1 ) * ( j - 2 ) / 2 + ( i - 1 ) );
			};

			for( uint32_t j = 1; j < n; ++j )
			{
				for( uint32_t i = 1; i + j < n; ++i )
				{
					interiorWeights.push_back( { edgeWeights[n - i - j], edgeWeights[i], edgeWeights[j] } );
				}
			}
			// Both sub-triangle kinds keep the winding of the corners
			for( uint32_t j = 0; j < n; ++j )
			{
				for( uint32_t i = 0; i + j < n; ++i )
				{
					triangles.insert( triangles.end(), { slot( i, j ), slot( i + 1, j ), slot( i, j + 1 ) } );
					if( i + j + 1 < n )
					{
						triangles.insert( triangles.end(), { slot( i + 1, j ), slot( i + 1, j + 1 ), slot( i, j + 1 ) } );
					}
				}
			}
		}

		uint32_t factor;
		uint32_t interiorCount;
		std::array<float, Tr2VoxelGeometry::s_maxTessellation + 1> edgeWeights = {}; // s / factor
		std::vector<std::array<float, 3>> interiorWeights; // corner weights of the interior slots, in slot order
		std::vector<uint8_t> triangles; // slots of the sub-triangles, 3 each
	};

	/**
	 * @brief Writes one attribute of the tessellated mesh: the source vertices, then the vertices of every edge, then the
	 * interior vertices of every triangle, in the order Tessellate numbers them. An attribute that was not computed stays empty.
	 * @param in The attribute of the source vertices.
	 * @param edges The edges of the source mesh.
	 * @param indices The source triangle indices.
	 * @param pattern The tessellation layout.
	 * @param vertexCount The vertex count of the tessellated mesh.
	 * @param finish Maps a blended value and the value of its first source to the stored value.
	 * @return The attribute of the tessellated mesh.
	 */
	template <typename T, typename Finish>
	static std::vector<T> TessellateAttribute( const std::vector<T>& in, const MeshEdges& edges, const std::vector<uint32_t>& indices, const TessellationPattern& pattern, size_t vertexCount, Finish finish )
	{
		std::vector<T> out;
		if( in.empty() )
		{
			return out;
		}
		const uint32_t n = pattern.factor;
		out.reserve( vertexCount );
		out.insert( out.end(), in.begin(), in.end() );
		// Weights depend only on the step from the lower vertex, and the two-way sum commutes, so an edge whose endpoints are
		// copies of another edge's (SplitNormals) blends bit-identical values whichever way round its copies are numbered
		for( const auto& [lo, hi] : edges.endpoints )
		{
			for( uint32_t s = 1; s < n; ++s )
			{
				out.push_back( finish( in[lo] * pattern.edgeWeights[n - s] + in[hi] * pattern.edgeWeights[s], in[lo] ) );
			}
		}
		if( pattern.interiorCount > 0 )
		{
			for( size_t t = 0; t < indices.size(); t += 3 )
			{
				const T& a = in[indices[t]];
				const T& b = in[indices[t + 1]];
				const T& c = in[indices[t + 2]];
				for( const auto& w : pattern.interiorWeights )
				{
					out.push_back( finish( a * w[0] + b * w[1] + c * w[2], a ) );
				}
			}
		}
		return out;
	}

	/**
	 * @brief Uniformly tessellates every triangle into factor^2 by splitting each edge into factor segments. The new vertices
	 * interpolate every attribute linearly (normals renormalized), so the surface stays flat; they are there for vertex
	 * shaders that displace at high frequency, not to follow the field or the cuts. Edge vertices are shared by the triangles
	 * using the same edge, and the copies SplitNormals makes along hard edges get bit-identical positions and smooth normals,
	 * so displacement opens no cracks. The vertex count is known from the edges up front, so every attribute is written in
	 * one pass of its own.
	 * @param mesh The mesh to tessellate; its vertices keep their indices in the result.
	 * @param edges The edges of the mesh, from FindEdges; they can be shared by every factor the mesh is tessellated with.
	 * @param factor Segments per edge, 2..Tr2VoxelGeometry::s_maxTessellation.
	 * @param cancel A flag to cancel the operation.
	 * @return The tessellated mesh.
	 */
	static TriangleMesh Tessellate( const TriangleMesh& mesh, const MeshEdges& edges, uint32_t factor, const std::atomic<bool>& cancel )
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
		std::array<uint32_t, ( Tr2VoxelGeometry::s_maxTessellation + 1 ) * ( Tr2VoxelGeometry::s_maxTessellation + 2 ) / 2> slots;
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

	/**
	 * @brief Computes signed curvature per vertex: how far the vertex stands out of its quad-perimeter ring along its normal, over the ring's
	 * mean edge length, so positive on ridges and negative in crevices. Each output is that raw value after its own number
	 * of smoothing passes (half the vertex plus half its ring's mean), centered on the mesh's median so a gently convex
	 * body reads neutral.
	 * @param positions The positions of the vertices.
	 * @param normals The normals of the vertices.
	 * @param neighbors The quad-perimeter adjacency of the vertices.
	 * @param outputComponents The components to compute; curvature and/or smoothed curvature.
	 * @return A pair of vectors: the first is the raw curvature values, the second is the smoothed curvature values.
	 */
	std::pair<std::vector<float>, std::vector<float>> ComputeCurvature( const std::vector<Vector3>& positions, const std::vector<Vector3>& normals, const PolygonNeighbors& neighbors, EnumFilter<Tr2VoxelGeometryComponents> outputComponents )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );

		std::vector<float> curvature;
		std::vector<float> smoothedCurvature;

		if( NeedsCurvature( outputComponents ) )
		{
			std::vector<Curvature> curvatures;
			if( outputComponents.HasBit( Tr2VoxelGeometryComponents::Curvature ) )
			{
				curvatures.push_back( { &curvature, s_curvaturePasses } );
			}
			if( outputComponents.HasBit( Tr2VoxelGeometryComponents::SmoothedCurvature ) )
			{
				curvatures.push_back( { &smoothedCurvature, s_smoothedCurvaturePasses } );
			}
			::ComputeCurvature( positions, normals, neighbors, curvatures );
		}
		return { std::move( curvature ), std::move( smoothedCurvature ) };
	}

	/**
	 * @brief Jacobi Laplacian smoothing: each vertex moves a fraction s_relaxAlpha toward the mean of its quad-perimeter neighbours
	 * @param positions The positions of the vertices.
	 * @param neighbors The quad-perimeter adjacency of the vertices.
	 * @param cancel A flag to cancel the operation.
	 */
	void Relax( std::vector<Vector3>& positions, const PolygonNeighbors& neighbors, const std::atomic<bool>& cancel ) const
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

	template <typename GetDualVertex>
	GeneratedMesh CreateBuffersImpl( GetDualVertex getDualVertex, bool withGradients, cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		if( m_dimensions.width == 0 || m_dimensions.height == 0 || m_dimensions.depth == 0 )
		{
			return {};
		}

		int32_t scale = int32_t( std::max( m_subdivision, 1u ) );

		const auto& field = GetSignedDistanceField( cancel );
		if( cancel )
		{
			return {};
		}
		// Cuts come from the full resolution field for every LOD, so coarser LODs cut along the same planes
		const Tr2SurfaceCuts surfaceCuts( field, m_dimensions, m_cutParams );
		// Downsampled copy for the coarser LODs; the cached field stays at full resolution
		std::optional<Tr2SignedDistanceField> downsampledField;
		const Tr2SignedDistanceField* lodField = &field;

		cmf::Span<cmf::VertexElement> decl = CreateVertexDeclaration( allocator );
		cmf::Span<cmf::MeshLod> lods;
		float positionScale = 1.0f;
		uint32_t tessellation = std::max( m_tessellation, 1u );

		for( uint32_t lod = 0; lod < m_outputSettings.lodLevels; )
		{
			auto grid = CreateSparseGrid( *lodField, scale, withGradients, cancel );
			if( cancel )
			{
				return {};
			}

			std::vector<Vector3> positions;
			std::vector<DataTag> dataTags;
			std::vector<uint32_t> quads;
			// Without a data tag channel the requested element reads zero
			const bool sampleDataTags = m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::DataTags ) && m_inputSettings.HasDataTagChannel();
			const int32_t fieldScale = int32_t( positionScale );
			Sweep(
				grid,
				cancel,
				[&]( const Int3& block ) { return getDualVertex( grid, *lodField, block, scale ); },
				[&]( const Int3& solidCell, const Int3& emptyCell ) {
					if( sampleDataTags )
					{
						dataTags.push_back( { GetDataTag( solidCell, scale, fieldScale ), GetDataTag( emptyCell, scale, fieldScale ) } );
					}
				},
				positions,
				quads );
			if( cancel )
			{
				return {};
			}
			if( m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::DataTags ) && !sampleDataTags )
			{
				dataTags.assign( positions.size(), {} );
			}
			if( quads.empty() )
			{
				return { lods, decl };
			}
			// Relax and curvature share the adjacency; surface cuts move vertices but keep the topology
			PolygonNeighbors neighbors;
			if( m_relaxIterations > 0 || NeedsCurvature( m_outputSettings.components ) )
			{
				neighbors = PolygonNeighbors( positions.size(), 4, quads );
			}
			Relax( positions, neighbors, cancel );
			if( cancel )
			{
				return {};
			}
			ApplySurfaceCuts( surfaceCuts, positionScale, positions, quads, cancel );
			if( cancel )
			{
				return {};
			}
			TriangleMesh mesh;
			mesh.indices = Triangulate( positions, quads );
			mesh.normals = ComputeNormals( positions, mesh.indices );
			std::tie( mesh.curvature, mesh.smoothedCurvature ) = ComputeCurvature( positions, mesh.normals, neighbors, m_outputSettings.components );
			if( m_outputSettings.components.HasBit( Tr2VoxelGeometryComponents::SplitNormals ) )
			{
				mesh.shadingNormals = SplitNormals( positions, mesh.normals, mesh.curvature, mesh.smoothedCurvature, dataTags, mesh.indices );
			}
			mesh.positions = std::move( positions );
			mesh.dataTags = std::move( dataTags );

			// A downsampled cell centre sits in the middle of the full resolution cells it merged
			const float gridOffset = ( positionScale - 1.f ) * 0.5f;
			const Vector3 offset = Vector3( float( m_dimensions.width ), float( m_dimensions.height ), float( m_dimensions.depth ) ) * -0.5f + Vector3( 0.5f, 0.5f, 0.5f ) + Vector3( gridOffset, gridOffset, gridOffset );
			const uint32_t latticeSize = uint32_t( std::max( { grid.m_latticeDims[0], grid.m_latticeDims[1], grid.m_latticeDims[2] } ) * scale );

			// Tessellation LODs share this mesh and its edges and come before any coarser geometry; each halves the factor down to
			// the bare mesh
			const MeshEdges edges = tessellation > 1 ? FindEdges( mesh.indices, mesh.positions.size() ) : MeshEdges{};
			for( ; lod < m_outputSettings.lodLevels; ++lod )
			{
				const TriangleMesh tessellated = tessellation > 1 ? Tessellate( mesh, edges, tessellation, cancel ) : TriangleMesh{};
				if( cancel )
				{
					return {};
				}
				const TriangleMesh& emitted = tessellation > 1 ? tessellated : mesh;
				cmf::Modify( lods, allocator ).emplace_back( AllocateBuffers( allocator, buffers, positionScale, offset, decl, emitted.positions, emitted.normals, emitted.shadingNormals, emitted.curvature, emitted.smoothedCurvature, emitted.dataTags, emitted.indices ) );
				if( lod > 0 )
				{
					lods[lod].threshold = latticeSize * tessellation * 3;
				}
				if( tessellation == 1 )
				{
					++lod;
					break;
				}
				tessellation /= 2;
			}
			if( lod == m_outputSettings.lodLevels )
			{
				break;
			}

			if( scale == 1 )
			{
				if( !downsampledField )
				{
					downsampledField = field;
				}
				downsampledField->DownSample();
				lodField = &*downsampledField;
				positionScale *= 2.0f;
			}
			else
			{
				scale = std::max( 1, scale / 2 );
			}
		}
		return { lods, decl };
	}

	/**
	 * @brief Data tag of the grid voxel nearest to a lattice cell. Cells of the empty ring around the lattice read the
	 * nearest voxel inside the grid.
	 * @param cell The lattice cell, -1..lattice per axis.
	 * @param scale The lattice subdivision.
	 * @param fieldScale Grid cells per field cell, 2^n after the field has been downsampled n times.
	 * @return The data tag channel value of the voxel.
	 */
	float GetDataTag( const Int3& cell, int32_t scale, int32_t fieldScale ) const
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

	const uint32_t m_subdivision;
	const uint32_t m_tessellation;
	const Tr2SurfaceCutParams m_cutParams;
	const uint32_t m_relaxIterations;

private:
	static constexpr float s_featureCos = 0.70710678f; // cos 45 degrees: quads parting wider than this meet at a feature edge
	static constexpr float s_cutRampSlope = 0.6f; // a cut grows at most this much per cell of mesh distance from a feature
	static constexpr int s_unfoldRounds = 3; // rounds of fold repair before a turned over quad's corners go uncut
	static constexpr std::array<float, 4> s_cutFractions = { 1.f, 0.5f, 0.25f, 0.f }; // the fractions of its cut a vertex steps down
	static constexpr float s_relaxAlpha = 0.5; // Laplacian relaxation strength per iteration
	static constexpr float s_shadingSplitDegrees = 120.f; // adjacent triangles folding wider than this split the shading normal
	static constexpr float s_minShadingArea = 0.05f; // triangles smaller than this, in grid cell units, shade with the smooth normal
	static constexpr uint32_t s_curvaturePasses = 2; // smoothing passes of the curvature element
	static constexpr uint32_t s_smoothedCurvaturePasses = 8; // smoothing passes of the smoothed curvature element, wide enough to hide per-cell ripple

	/**
	 * @brief Computes the area-weighted normal of a quad from its diagonals, outward by the emitted winding.
	 * @param positions A vector of vertex positions.
	 * @param quads A flat array of vertex indices where each consecutive group of 4 indices defines one quad.
	 * @param q The index of the quad to compute the normal for.
	 * @return The area-weighted normal vector of the specified quad.
	 */
	static Vector3 GetQuadNormal( const std::vector<Vector3>& positions, const std::vector<uint32_t>& quads, size_t q )
	{
		const Vector3& p0 = positions[quads[q * 4]];
		const Vector3& p1 = positions[quads[q * 4 + 1]];
		const Vector3& p2 = positions[quads[q * 4 + 2]];
		const Vector3& p3 = positions[quads[q * 4 + 3]];
		return Cross( p2 - p0, p3 - p1 );
	}
};


/**
 * @brief Builds mesh buffers using the Surface Nets dual-vertex algorithm.
 */
class SurfaceNetsBuilder : public DualGridBuilder
{
public:
	SurfaceNetsBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams ) :
		DualGridBuilder( std::move( inputSettings ), outputSettings, subdivision, tessellation, relaxIterations, cutParams )
	{
	}

protected:
	GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) override
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );

		return CreateBuffersImpl( GetDualVertex, false, allocator, buffers, cancel );
	}

private:
	static constexpr float s_tMin = 0.10; // bound of the edge crossing interpolant off 0/1

	/**
	 * @brief Calculates the position of a new vertex based on the dual contouring algorithm, which places the vertex at the average of the edge crossings of a block in a signed distance field.
	 * @param grid The sparse grid containing the field and occupancy data.
	 * @param sdf The signed distance field.
	 * @param block The coordinates of the block.
	 * @param scale The scale factor.
	 * @return The position of the new vertex.
	 */
	static Vector3 GetDualVertex( const SparseGrid& grid, const Tr2SignedDistanceField&, const Int3& block, int32_t scale )
	{
		const SparseGrid::BlockCells cells = grid.GetBlock( block );
		Vector3 sum = { 0.0, 0.0, 0.0 };
		int32_t count = 0;
		for( const BlockEdge& edge : s_blockEdges )
		{
			const Int3& lo = edge.lo;
			const Int3& hi = edge.hi;
			const int32_t ia = edge.loCorner;
			const int32_t ib = edge.hiCorner;
			if( cells.occupancy[ia] == cells.occupancy[ib] )
			{
				continue;
			}
			const bool loSolid = cells.occupancy[ia] != 0;
			const Int3& solidOffset = loSolid ? lo : hi;
			const Int3& emptyOffset = loSolid ? hi : lo;
			const float da = cells.field[loSolid ? ia : ib];
			const float db = cells.field[loSolid ? ib : ia];
			float t = 0.5;
			// NaN is a cell without a field value, so split the edge
			if( !std::isnan( da ) && !std::isnan( db ) && da != db )
			{
				t = std::min( std::max( da / ( da - db ), s_tMin ), float( 1.0 - s_tMin ) );
			}
			for( int j = 0; j < 3; ++j )
			{
				sum[j] += solidOffset[j] + t * ( emptyOffset[j] - solidOffset[j] );
			}
			++count;
		}
		Vector3 result;
		for( int j = 0; j < 3; ++j )
		{
			const float position = block[j] + sum[j] / count;
			result[j] = std::min( std::max( position, block[j] + s_roamMargin ), block[j] + 1 - s_roamMargin ) / scale;
		}
		return result;
	}
};


/**
 * @brief Builds mesh buffers using the Dual Contouring dual-vertex algorithm.
 */
class DualContouringBuilder : public DualGridBuilder
{
public:
	DualContouringBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams ) :
		DualGridBuilder( std::move( inputSettings ), outputSettings, subdivision, tessellation, relaxIterations, cutParams )
	{
	}

protected:
	GeneratedMesh CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel ) override
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );

		return CreateBuffersImpl( GetDualVertex, true, allocator, buffers, cancel );
	}

private:
	using Mat3 = std::array<std::array<float, 3>, 3>;

	static constexpr float s_eigenTruncation = 0.01; // QEF eigenvalues below this fraction of the largest are dropped
	static constexpr int s_jacobiSweeps = 6; // cyclic Jacobi sweeps of the 3x3 QEF eigen decomposition
	static constexpr float s_eigenMinimum = 1e-6f; // QEF eigenvalues at or below this are dropped regardless of the largest
	static constexpr float s_flatMinTrace = 1e-6f; // QEFs with a smaller trace skip the flat fast path
	static constexpr float s_flatMargin = 0.9f; // safety factor on the flat test, leaving borderline QEFs to the full solve
	static constexpr int s_flatPowerIterations = 2; // power iterations for the dominant eigenvector of a flat QEF

	/**
	 * @brief Computes a gradient vector from a signed distance field at a given cell, using direct lookup at scale 1 or the grid's
	 * interpolated sample gradients for other scales, falling back to sampled lookup for cells the grid has none for.
	 * @param grid The sparse grid, whose cached sample gradients are used where it has them.
	 * @param axes The block's split into bricks (SparseGrid::GetBlockAxes).
	 * @param corner The cell's corner of the block, indexed as in SparseGrid::BlockCells.
	 * @param field The signed distance field to query.
	 * @param cell The integer cell coordinates used as the gradient sample position.
	 * @param scale The sampling scale factor. A value of 1 uses direct cell gradient lookup; other values use scaled sampling.
	 * @return The gradient vector at the requested position, obtained either directly or via scaled sampling.
	 */
	static Vector3 GetGradient( const SparseGrid& grid, const SparseGrid::BlockAxes& axes, int32_t corner, const Tr2SignedDistanceField& field, const Int3& cell, int32_t scale )
	{
		if( scale == 1 )
		{
			return field.GetGradient( cell[0], cell[1], cell[2] );
		}
		Vector3 gradient;
		if( grid.GetGradient( axes, corner, gradient ) )
		{
			return gradient;
		}
		return field.SampleGradient( Vector3( float( cell[0] ), float( cell[1] ), float( cell[2] ) ) / float( scale ) );
	}

	/**
	 * @brief Cyclic Jacobi eigen decomposition of a symmetric 3x3 matrix.
	 * @param a The symmetric 3x3 matrix to decompose. On return, a is diagonal (the eigenvalues).
	 * @param v The matrix to store the eigenvectors. On return, the columns of v are the matching eigenvectors.
	 */
	static void Eigendecompose( Mat3& a, Mat3& v )
	{
		v = { { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
		for( int sweep = 0; sweep < s_jacobiSweeps; ++sweep )
		{
			for( int p = 0; p < 2; ++p )
			{
				for( int q = p + 1; q < 3; ++q )
				{
					if( std::abs( a[p][q] ) < 1e-9 )
					{
						continue;
					}
					// Rotation in the (p, q) plane zeroing a[p][q]: a = J^T a J, v = v J
					const float theta = ( a[q][q] - a[p][p] ) / ( 2 * a[p][q] );
					const float t = ( theta >= 0 ? 1.f : -1.f ) / ( std::abs( theta ) + std::sqrt( theta * theta + 1 ) );
					const float c = 1 / std::sqrt( t * t + 1 );
					const float s = t * c;
					for( int k = 0; k < 3; ++k )
					{
						const float akp = a[k][p];
						const float akq = a[k][q];
						a[k][p] = c * akp - s * akq;
						a[k][q] = s * akp + c * akq;
					}
					for( int k = 0; k < 3; ++k )
					{
						const float apk = a[p][k];
						const float aqk = a[q][k];
						a[p][k] = c * apk - s * aqk;
						a[q][k] = s * apk + c * aqk;
					}
					for( int k = 0; k < 3; ++k )
					{
						const float vkp = v[k][p];
						const float vkq = v[k][q];
						v[k][p] = c * vkp - s * vkq;
						v[k][q] = s * vkp + c * vkq;
					}
				}
			}
		}
	}

	/**
	 * @brief Computes a dual-contouring vertex for a voxel block by finding sign-change edge crossings, fitting a local QEF with normal-equation/eigendecomposition 
	 * stabilization, and clamping the result inside the block before converting to scaled space.
	 * @param grid The sparse grid containing occupancy, field values and cached sample gradients.
	 * @param field Signed-distance field used to evaluate gradients at crossing endpoints.
	 * @param block Integer block coordinate (minimum cell corner) where the dual vertex is generated.
	 * @param scale Grid-to-output scale factor used to map block-local coordinates to final position.
	 * @return A Vector3 position of the block's dual vertex in scaled coordinates, constrained to remain within the block interior margin.
	 */
	static Vector3 GetDualVertex( const SparseGrid& grid, const Tr2SignedDistanceField& field, const Int3& block, int32_t scale )
	{
		// Minimiser of the quadric error sum( ( n_i . ( x - p_i ) )^2 ) over the sign crossings p_i on the block's 12 edges with
		// unit SDF gradients n_i. Solved about the crossings' mass point with a truncated pseudo-inverse, so flat and edge-like
		// blocks fall back toward the mass point along their unconstrained directions, then clamped to the block's inset unit
		// cube and scaled back into grid cell space

		// Crossings are relative to the block's minimum cell to keep the solve well conditioned
		const SparseGrid::BlockAxes axes = grid.GetBlockAxes( block );
		const SparseGrid::BlockCells cells = grid.GetBlock( axes );

		// Each corner is shared by three edges, so its gradient is looked up at most once
		std::array<Vector3, 8> gradients;
		uint32_t loadedGradients = 0;
		const auto cornerGradient = [&]( int32_t corner ) -> const Vector3& {
			if( !( loadedGradients & ( 1u << corner ) ) )
			{
				loadedGradients |= 1u << corner;
				const Int3 cell = { block[0] + ( corner & 1 ), block[1] + ( ( corner >> 1 ) & 1 ), block[2] + ( corner >> 2 ) };
				gradients[corner] = GetGradient( grid, axes, corner, field, cell, scale );
			}
			return gradients[corner];
		};

		std::array<Vector3, 12> points;
		std::array<Vector3, 12> normals;
		int32_t count = 0;
		for( const BlockEdge& edge : s_blockEdges )
		{
			const Int3& lo = edge.lo;
			const Int3& hi = edge.hi;
			const int32_t ia = edge.loCorner;
			const int32_t ib = edge.hiCorner;
			if( cells.occupancy[ia] == cells.occupancy[ib] )
			{
				continue;
			}
			const float da = cells.field[ia];
			const float db = cells.field[ib];
			float t = 0.5;
			// NaN is a cell without a field value, so split the edge
			if( !std::isnan( da ) && !std::isnan( db ) && da != db )
			{
				t = std::min( std::max( da / ( da - db ), float( 0.0 ) ), float( 1.0 ) );
			}
			const Vector3& ga = cornerGradient( ia );
			const Vector3& gb = cornerGradient( ib );
			Vector3& point = points[count];
			Vector3& normal = normals[count];
			for( int j = 0; j < 3; ++j )
			{
				point[j] = lo[j] + t * ( hi[j] - lo[j] );
				normal[j] = ga[j] + t * ( gb[j] - ga[j] );
			}
			const float length = std::sqrt( normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] );
			if( length > 1e-6 )
			{
				normal = { normal[0] / length, normal[1] / length, normal[2] / length };
			}
			else
			{
				// Flat field, the crossing only contributes to the mass point
				normal = { 0.0, 0.0, 0.0 };
			}
			++count;
		}

		Vector3 massPoint = { 0.0, 0.0, 0.0 };
		for( int32_t i = 0; i < count; ++i )
		{
			for( int j = 0; j < 3; ++j )
			{
				massPoint[j] += points[i][j] / count;
			}
		}

		// Normal equations A^T A x = A^T b about the mass point, b_i = n_i . ( p_i - massPoint )
		Mat3 ata = {};
		Vector3 atb = { 0.0, 0.0, 0.0 };
		for( int32_t i = 0; i < count; ++i )
		{
			const auto& n = normals[i];
			const float b = n[0] * ( points[i][0] - massPoint[0] ) + n[1] * ( points[i][1] - massPoint[1] ) + n[2] * ( points[i][2] - massPoint[2] );
			for( int r = 0; r < 3; ++r )
			{
				for( int c = 0; c < 3; ++c )
				{
					ata[r][c] += n[r] * n[c];
				}
				atb[r] += n[r] * b;
			}
		}

		// x = massPoint + V diag( 1 / lambda, truncated ) V^T A^T b
		Vector3 offset = { 0.0, 0.0, 0.0 };
		if( !SolveFlatQef( ata, atb, offset ) )
		{
			SolveQef( ata, atb, offset );
		}

		Vector3 result;
		for( int j = 0; j < 3; ++j )
		{
			const float position = std::min( std::max( massPoint[j] + offset[j], s_roamMargin ), float( 1.0 - s_roamMargin ) );
			result[j] = ( block[j] + position ) / scale;
		}
		return result;
	}

	/**
	 * @brief Fast path of SolveQef for the common flat block, where only the largest eigenvalue of A^T A survives truncation.
	 * The eigenvalues are bounded in closed form from the trace and the sum of the principal 2x2 minors, and the dominant
	 * eigenvector is found by power iteration, which converges by the truncated eigenvalue ratio (at most s_eigenTruncation)
	 * per step.
	 * @param ata The symmetric positive semi-definite matrix A^T A.
	 * @param atb The vector A^T b.
	 * @param offset Receives the truncated pseudo-inverse solution when the block is flat.
	 * @return False, leaving offset untouched, when the block cannot be proven flat; the caller then uses SolveQef.
	 */
	static bool SolveFlatQef( const Mat3& ata, const Vector3& atb, Vector3& offset )
	{
		// With eigenvalues l1 >= l2 >= l3 >= 0, trace T and minor sum M = l1 l2 + l1 l3 + l2 l3: s = l2 + l3 satisfies
		// ( T - s ) s <= M, and since l1 >= T / 3 also s <= 2T / 3. While M < 2T^2 / 9 this confines s below the smaller root of
		// ( T - s ) s = M, so ( T - s0 ) s0 >= M proves s <= s0. With s0 = c T / ( 1 + c ) that gives l2, l3 <= s <= c l1
		const float trace = ata[0][0] + ata[1][1] + ata[2][2];
		if( !( trace > s_flatMinTrace ) )
		{
			return false;
		}
		const float minors = ata[0][0] * ata[1][1] - ata[0][1] * ata[0][1] + ata[0][0] * ata[2][2] - ata[0][2] * ata[0][2] + ata[1][1] * ata[2][2] - ata[1][2] * ata[1][2];
		const float s0 = s_eigenTruncation * trace / ( 1 + s_eigenTruncation );
		if( minors > s_flatMargin * ( trace - s0 ) * s0 )
		{
			return false;
		}

		// Power iteration from the column of the largest diagonal entry, which has a dominant eigenvector component of at least
		// about 1 / sqrt( 3 ); each step is scaled by 1 / T to stay in range
		int32_t column = 0;
		if( ata[1][1] > ata[column][column] )
		{
			column = 1;
		}
		if( ata[2][2] > ata[column][column] )
		{
			column = 2;
		}
		const float invTrace = 1 / trace;
		Vector3 v = { ata[0][column] * invTrace, ata[1][column] * invTrace, ata[2][column] * invTrace };
		Vector3 av;
		for( int iteration = 0; iteration < s_flatPowerIterations; ++iteration )
		{
			for( int r = 0; r < 3; ++r )
			{
				av[r] = ( ata[r][0] * v[0] + ata[r][1] * v[1] + ata[r][2] * v[2] ) * invTrace;
			}
			v = av;
		}

		// offset = u ( u . atb ) / l1 for the unit eigenvector u = v / |v|, with l1 = v . A v / |v|^2
		for( int r = 0; r < 3; ++r )
		{
			av[r] = ata[r][0] * v[0] + ata[r][1] * v[1] + ata[r][2] * v[2];
		}
		const float vav = v[0] * av[0] + v[1] * av[1] + v[2] * av[2];
		const float vv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
		if( !( vav > s_eigenMinimum * vv ) )
		{
			return false;
		}
		const float projection = ( v[0] * atb[0] + v[1] * atb[1] + v[2] * atb[2] ) / vav;
		for( int j = 0; j < 3; ++j )
		{
			offset[j] = v[j] * projection;
		}
		return true;
	}

	/**
	 * @brief Solves the QEF normal equations with a truncated pseudo-inverse from the eigen decomposition of A^T A.
	 * @param ata The symmetric positive semi-definite matrix A^T A; overwritten by the decomposition.
	 * @param atb The vector A^T b.
	 * @param offset Receives V diag( 1 / lambda, truncated ) V^T A^T b.
	 */
	static void SolveQef( Mat3& ata, const Vector3& atb, Vector3& offset )
	{
		Mat3 eigenvectors;
		Eigendecompose( ata, eigenvectors );
		const float largest = std::max( { ata[0][0], ata[1][1], ata[2][2] } );
		offset = { 0.0, 0.0, 0.0 };
		for( int k = 0; k < 3; ++k )
		{
			const float lambda = ata[k][k];
			if( lambda <= s_eigenTruncation * largest || lambda <= s_eigenMinimum )
			{
				continue;
			}
			const float projection = ( eigenvectors[0][k] * atb[0] + eigenvectors[1][k] * atb[1] + eigenvectors[2][k] * atb[2] ) / lambda;
			for( int j = 0; j < 3; ++j )
			{
				offset[j] += eigenvectors[j][k] * projection;
			}
		}
	}
};


}


BlueStdResult Tr2VoxelGeometry::Create( Be::Optional<Tr2VoxelData*> voxelData, Be::Optional<int32_t> shapeChannelIndex, Be::Optional<int32_t> occupancyChannelIndex )
{
	auto shapeChannel = shapeChannelIndex.IsAssigned() ? shapeChannelIndex.GetValue() : -1;
	auto occupancyChannel = occupancyChannelIndex.IsAssigned() ? occupancyChannelIndex.GetValue() : -1;
	if( m_voxelData == voxelData && SameChannelIndex( m_shapeChannelIndex, shapeChannel ) && SameChannelIndex( m_occupancyChannelIndex, occupancyChannel ) )
	{
		return {};
	}

	if( voxelData.GetValue() )
	{
		if( shapeChannel >= 0 )
		{
			if( shapeChannel >= voxelData.GetValue()->GetPayloadChannelCount() )
			{
				return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Invalid shape channel index" );
			}
			if( !Tr2SignedDistanceField::IsValidSdfChannelType( voxelData.GetValue()->GetPayloadType( shapeChannel ) ) )
			{
				return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Not supported shape channel type" );
			}
		}

		if( occupancyChannel >= 0 )
		{
			if( occupancyChannel >= voxelData.GetValue()->GetPayloadChannelCount() )
			{
				return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Invalid occupancy channel index" );
			}
			if( !Tr2SignedDistanceField::IsValidOccupancyChannelType( voxelData.GetValue()->GetPayloadType( occupancyChannel ) ) )
			{
				return BlueStdResult( BLUE_STD_RESULT_VALUE_ERROR, "Not supported occupancy channel type" );
			}
		}
	}

	m_shapeChannelIndex = shapeChannel;
	m_occupancyChannelIndex = occupancyChannel;
	if( m_voxelData )
	{
		m_voxelData->m_onDataChanged.UnregisterListener( this );
	}
	m_voxelData = voxelData;
	if( m_voxelData )
	{
		m_voxelData->m_onDataChanged.RegisterListener<Tr2VoxelGeometry, &Tr2VoxelGeometry::DataModified>( this );
	}
	TryRebuild();
	return {};
}

bool Tr2VoxelGeometry::Initialize()
{
	Rebuild();
	return true;
}

bool Tr2VoxelGeometry::OnModified( Be::Var* )
{
	TryRebuild();
	return true;
}

IRootPtr Tr2VoxelGeometry::GetVoxelData() const
{
	return m_voxelData.p;
}

void Tr2VoxelGeometry::SetVoxelData( Tr2VoxelData* voxelData )
{
	if( m_voxelData == voxelData )
	{
		return;
	}
	if( m_voxelData )
	{
		m_voxelData->m_onDataChanged.UnregisterListener( this );
	}
	m_voxelData = voxelData;
	if( m_voxelData )
	{
		m_voxelData->m_onDataChanged.RegisterListener<Tr2VoxelGeometry, &Tr2VoxelGeometry::DataModified>( this );
	}
	TryRebuild();
}

int32_t Tr2VoxelGeometry::GetShapeChannelIndex() const
{
	return m_shapeChannelIndex;
}

void Tr2VoxelGeometry::SetShapeChannelIndex( int32_t channelIndex )
{
	if( SameChannelIndex( m_shapeChannelIndex, channelIndex ) )
	{
		m_shapeChannelIndex = channelIndex;
		return;
	}
	m_shapeChannelIndex = channelIndex;
	TryRebuild();
}

float Tr2VoxelGeometry::GetShapeChannelScale() const
{
	return m_shapeTransform.scale;
}

void Tr2VoxelGeometry::SetShapeChannelScale( float scale )
{
	if( m_shapeTransform.scale == scale )
	{
		return;
	}
	m_shapeTransform.scale = scale;
	TryRebuild();
}

float Tr2VoxelGeometry::GetShapeChannelOffset() const
{
	return m_shapeTransform.offset;
}

void Tr2VoxelGeometry::SetShapeChannelOffset( float offset )
{
	if( m_shapeTransform.offset == offset )
	{
		return;
	}
	m_shapeTransform.offset = offset;
	TryRebuild();
}


int32_t Tr2VoxelGeometry::GetOccupancyChannelIndex() const
{
	return m_occupancyChannelIndex;
}

void Tr2VoxelGeometry::SetOccupancyChannelIndex( int32_t channelIndex )
{
	if( SameChannelIndex( m_occupancyChannelIndex, channelIndex ) )
	{
		m_occupancyChannelIndex = channelIndex;
		return;
	}
	m_occupancyChannelIndex = channelIndex;
	TryRebuild();
}

int32_t Tr2VoxelGeometry::GetDataTagChannelIndex() const
{
	return m_dataTagChannelIndex;
}

void Tr2VoxelGeometry::SetDataTagChannelIndex( int32_t channelIndex )
{
	if( SameChannelIndex( m_dataTagChannelIndex, channelIndex ) )
	{
		m_dataTagChannelIndex = channelIndex;
		return;
	}
	m_dataTagChannelIndex = channelIndex;
	TryRebuild();
}

uint32_t Tr2VoxelGeometry::GetSubdivision() const
{
	return m_subdivision;
}

void Tr2VoxelGeometry::SetSubdivision( uint32_t subdivision )
{
	if( m_subdivision == subdivision )
	{
		return;
	}
	m_subdivision = subdivision;
	TryRebuild();
}

uint32_t Tr2VoxelGeometry::GetTessellation() const
{
	return m_tessellation;
}

void Tr2VoxelGeometry::SetTessellation( uint32_t tessellation )
{
	tessellation = std::clamp( tessellation, uint32_t( 1 ), s_maxTessellation );
	if( m_tessellation == tessellation )
	{
		return;
	}
	m_tessellation = tessellation;
	TryRebuild();
}

uint32_t Tr2VoxelGeometry::GetRelaxIterations() const
{
	return m_relaxIterations;
}

void Tr2VoxelGeometry::SetRelaxIterations( uint32_t relaxIterations )
{
	if( m_relaxIterations == relaxIterations )
	{
		return;
	}
	m_relaxIterations = relaxIterations;
	TryRebuild();
}

uint32_t Tr2VoxelGeometry::GetLodLevels() const
{
	return m_lodLevels;
}

void Tr2VoxelGeometry::SetLodLevels( uint32_t lodLevels )
{
	lodLevels = std::max( lodLevels, uint32_t( 1 ) );
	if( m_lodLevels == lodLevels )
	{
		return;
	}
	m_lodLevels = lodLevels;
	TryRebuild();
}

uint32_t Tr2VoxelGeometry::GetMethod() const
{
	return static_cast<uint32_t>( m_method );
}

void Tr2VoxelGeometry::SetMethod( Method method )
{
	if( m_method == method )
	{
		return;
	}
	m_method = method;
	TryRebuild();
}

uint32_t Tr2VoxelGeometry::GetCutSeed() const
{
	return m_cutSeed;
}

void Tr2VoxelGeometry::SetCutSeed( uint32_t cutSeed )
{
	if( m_cutSeed == cutSeed )
	{
		return;
	}
	m_cutSeed = cutSeed;
	TryRebuild();
}

float Tr2VoxelGeometry::GetFacetSpacing() const
{
	return m_facetSpacing;
}

void Tr2VoxelGeometry::SetFacetSpacing( float facetSpacing )
{
	if( m_facetSpacing == facetSpacing )
	{
		return;
	}
	m_facetSpacing = facetSpacing;
	TryRebuild();
}

float Tr2VoxelGeometry::GetFacetDepth() const
{
	return m_facetDepth;
}

void Tr2VoxelGeometry::SetFacetDepth( float facetDepth )
{
	if( m_facetDepth == facetDepth )
	{
		return;
	}
	m_facetDepth = facetDepth;
	TryRebuild();
}

float Tr2VoxelGeometry::GetFacetMaxCut() const
{
	return m_facetMaxCut;
}

void Tr2VoxelGeometry::SetFacetMaxCut( float facetMaxCut )
{
	if( m_facetMaxCut == facetMaxCut )
	{
		return;
	}
	m_facetMaxCut = facetMaxCut;
	TryRebuild();
}

float Tr2VoxelGeometry::GetCleaveDepth() const
{
	return m_cleaveDepth;
}

void Tr2VoxelGeometry::SetCleaveDepth( float cleaveDepth )
{
	if( m_cleaveDepth == cleaveDepth )
	{
		return;
	}
	m_cleaveDepth = cleaveDepth;
	TryRebuild();
}

bool Tr2VoxelGeometry::GetPackedTangents() const
{
	return m_packedTangents;
}

void Tr2VoxelGeometry::SetPackedTangents( bool packedTangents )
{
	if( m_packedTangents == packedTangents )
	{
		return;
	}
	m_packedTangents = packedTangents;
	TryRebuild();
}

void Tr2VoxelGeometry::LockBuild()
{
	++m_buildLock;
}

void Tr2VoxelGeometry::UnlockBuild()
{
	CCP_ASSERT_M( m_buildLock > 0, "UnlockBuild called without matching LockBuild" );
	--m_buildLock;
	if( m_buildLock == 0 && m_rebuildPending )
	{
		m_rebuildPending = false;
		Rebuild();
	}
}

void Tr2VoxelGeometry::DataModified( Tr2VoxelData::ModifiedChannels modifiedChannels )
{
	const bool dataTagsModified = m_components.HasBit( Tr2VoxelGeometryComponents::DataTags ) && modifiedChannels.IsChannelModified( m_dataTagChannelIndex );
	if( modifiedChannels.IsChannelModified( m_shapeChannelIndex ) || modifiedChannels.IsChannelModified( m_occupancyChannelIndex ) || dataTagsModified )
	{
		TryRebuild();
	}
}

void Tr2VoxelGeometry::TryRebuild()
{
	if( m_buildLock > 0 )
	{
		m_rebuildPending = true;
		return;
	}
	m_rebuildPending = false;
	Rebuild();
}

std::unique_ptr<Tr2ProceduralGeometryBuilder> Tr2VoxelGeometry::CreateBuilder() const
{
	if( !m_voxelData )
	{
		return std::make_unique<EmptyBuilder>();
	}

	// Shape is defined by an SDF channel, or occupancy, or both.
	auto shapeSnapshot = m_voxelData->GetPayloadSnapshot( m_shapeChannelIndex );
	if( shapeSnapshot.m_data && !Tr2SignedDistanceField::IsValidSdfChannelType( shapeSnapshot.m_type ) )
	{
		return std::make_unique<EmptyBuilder>();
	}
	auto occupancySnapshot = m_voxelData->GetPayloadSnapshot( m_occupancyChannelIndex );
	if( occupancySnapshot.m_data && !Tr2SignedDistanceField::IsValidOccupancyChannelType( occupancySnapshot.m_type ) )
	{
		return std::make_unique<EmptyBuilder>();
	}
	if( !shapeSnapshot.m_data && !occupancySnapshot.m_data )
	{
		return std::make_unique<EmptyBuilder>();
	}
	// An unusable data tag channel leaves the tags zero rather than failing the build
	auto dataTagSnapshot = m_voxelData->GetPayloadSnapshot( m_dataTagChannelIndex );
	if( dataTagSnapshot.m_data && !IsValidDataTagChannelType( dataTagSnapshot.m_type ) )
	{
		CCP_LOGWARN( "Tr2VoxelGeometry: data tag channel %d is not a one-component float channel", m_dataTagChannelIndex );
	}

	Tr2SurfaceCutParams cutParams;
	cutParams.seed = m_cutSeed;
	cutParams.facetSpacing = m_facetSpacing;
	cutParams.facetDepth = m_facetDepth;
	cutParams.facetMaxCut = m_facetMaxCut;
	cutParams.cleaveDepth = m_cleaveDepth;

	auto inputSettings = InputSettings{
		std::move( shapeSnapshot ), m_shapeTransform, std::move( occupancySnapshot ), std::move( dataTagSnapshot )
	};
	auto outputSettings = OutputSettings{
		m_components, m_lodLevels, m_packedTangents
	};

	// The persisted attribute bypasses the setter's clamp
	const uint32_t tessellation = std::clamp( m_tessellation, uint32_t( 1 ), s_maxTessellation );

	switch( m_method )
	{
	case Method::Simple:
		return std::make_unique<SimpleBuilder>( std::move( inputSettings ), outputSettings );
	case Method::SurfaceNets:
		return std::make_unique<SurfaceNetsBuilder>( std::move( inputSettings ), outputSettings, m_subdivision, tessellation, m_relaxIterations, cutParams );
	case Method::DualContouring:
		return std::make_unique<DualContouringBuilder>( std::move( inputSettings ), outputSettings, m_subdivision, tessellation, m_relaxIterations, cutParams );
	default:
		return std::make_unique<EmptyBuilder>();
	}
}

BlueStdResult Tr2VoxelGeometry::TestBuildFile( const char* resPath )
{
	auto builder = CreateBuilder();

	cmf::MemoryAllocator allocator;
	cmf::BufferManager buffers( allocator );
	cmf::Data data;
	std::atomic_bool cancel = false;

	if( !builder->BuildCmf( allocator, buffers, cancel, data ) )
	{
		return BlueStdResult( BLUE_STD_RESULT_RUNTIME_ERROR );
	}

	auto contents = cmf::BuildFile( data, buffers );
	auto path = BePaths->ResolvePathForWritingW( static_cast<const wchar_t*>( CA2W( resPath ) ) );

	FILE* file = nullptr;
	fopen_s( &file, CW2A( path.c_str() ), "wb" );
	if( !file )
	{
		return BlueStdResult( BLUE_STD_RESULT_OS_ERROR );
	}
	if( fwrite( contents.data(), 1, contents.size(), file ) != contents.size() )
	{
		fclose( file );
		return BlueStdResult( BLUE_STD_RESULT_IO_ERROR );
	}
	fclose( file );
	return {};
}