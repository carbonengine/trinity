// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "BaseMeshBuilder.h"
#include <cmf/bounds.h>
#include <numeric>


namespace voxelUtils
{
bool IsValidDataTagChannelType( const Tr2VoxelData::PayloadType& type )
{
	return type.elementCount == 1 && ( type.type == Tr2VoxelDataType::Int8 || type.type == Tr2VoxelDataType::Boolean );
}


bool BaseMeshBuilder::InputSettings::HasShapeChannel() const
{
	return shape && Tr2SignedDistanceField::IsValidSdfChannelType( shape.m_type );
}

bool BaseMeshBuilder::InputSettings::HasOccupancyChannel() const
{
	return occupancy && Tr2SignedDistanceField::IsValidOccupancyChannelType( occupancy.m_type );
}

bool BaseMeshBuilder::InputSettings::HasDataTagChannel() const
{
	return tags && voxelUtils::IsValidDataTagChannelType( tags.m_type );
}

Tr2VoxelData::Dimensions BaseMeshBuilder::InputSettings::GetDimensions() const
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


BaseMeshBuilder::BaseMeshBuilder( InputSettings inputSettings, OutputSettings outputSettings ) :
	m_inputSettings( std::move( inputSettings ) ),
	m_outputSettings( std::move( outputSettings ) ),
	m_dimensions( m_inputSettings.GetDimensions() )
{
}

bool BaseMeshBuilder::BuildCmf( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel, cmf::Data& data )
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

Tr2SignedDistanceField& BaseMeshBuilder::GetSignedDistanceField( const std::atomic<bool>& cancel )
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

cmf::Span<cmf::VertexElement> BaseMeshBuilder::CreateVertexDeclaration( cmf::MemoryAllocator& allocator ) const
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
	if( m_outputSettings.components.HasBit( GeometryComponents::SmoothNormals ) )
	{
		addElement( m_outputSettings.packedTangents ? cmf::Usage::PackedTangent : cmf::Usage::Normal, 0, cmf::ElementType::Float16, 4 );
	}
	if( m_outputSettings.components.HasBit( GeometryComponents::SplitNormals ) )
	{
		addElement( m_outputSettings.packedTangents ? cmf::Usage::PackedTangent : cmf::Usage::Normal, 1, cmf::ElementType::Float16, 4 );
	}

	const auto hasExtraData = m_outputSettings.components.HasBit( GeometryComponents::Curvature ) ||
		m_outputSettings.components.HasBit( GeometryComponents::SmoothedCurvature ) ||
		m_outputSettings.components.HasBit( GeometryComponents::DataTags );
	if( hasExtraData )
	{
		addElement( cmf::Usage::TexCoord, 0, cmf::ElementType::Int8Norm, 4 );
	}
	return decl;
}

cmf::MeshLod BaseMeshBuilder::AllocateBuffers(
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
	const bool writeCurvature = m_outputSettings.components.HasBit( GeometryComponents::Curvature ) && !curvature.empty();
	const bool writeSmoothedCurvature = m_outputSettings.components.HasBit( GeometryComponents::SmoothedCurvature ) && !smoothedCurvature.empty();
	const bool writeDataTags = m_outputSettings.components.HasBit( GeometryComponents::DataTags ) && !dataTags.empty();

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
}
