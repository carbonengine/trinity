// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2VoxelGeometry.h"
#include "Builders/SimpleBuilder.h"
#include "Builders/SurfaceNetsBuilder.h"
#include "Builders/DualContouringBuilder.h"
#include <cmf/writer.h>
#include <numeric>


namespace
{

bool SameChannelIndex( int32_t a, int32_t b )
{
	return a == b || ( a < 0 && b < 0 );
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
			if( !voxelUtils::SignedDistanceField::IsValidSdfChannelType( voxelData.GetValue()->GetPayloadType( shapeChannel ) ) )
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
			if( !voxelUtils::SignedDistanceField::IsValidOccupancyChannelType( voxelData.GetValue()->GetPayloadType( occupancyChannel ) ) )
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
	tessellation = std::clamp( tessellation, uint32_t( 1 ), voxelUtils::DualGridBuilder::s_maxTessellation );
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
	if( shapeSnapshot.m_data && !voxelUtils::SignedDistanceField::IsValidSdfChannelType( shapeSnapshot.m_type ) )
	{
		return std::make_unique<EmptyBuilder>();
	}
	auto occupancySnapshot = m_voxelData->GetPayloadSnapshot( m_occupancyChannelIndex );
	if( occupancySnapshot.m_data && !voxelUtils::SignedDistanceField::IsValidOccupancyChannelType( occupancySnapshot.m_type ) )
	{
		return std::make_unique<EmptyBuilder>();
	}
	if( !shapeSnapshot.m_data && !occupancySnapshot.m_data )
	{
		return std::make_unique<EmptyBuilder>();
	}
	// An unusable data tag channel leaves the tags zero rather than failing the build
	auto dataTagSnapshot = m_voxelData->GetPayloadSnapshot( m_dataTagChannelIndex );
	if( dataTagSnapshot.m_data && !voxelUtils::IsValidDataTagChannelType( dataTagSnapshot.m_type ) )
	{
		CCP_LOGWARN( "Tr2VoxelGeometry: data tag channel %d is not a one-component float channel", m_dataTagChannelIndex );
	}

	voxelUtils::SurfaceCutParams cutParams;
	cutParams.seed = m_cutSeed;
	cutParams.facetSpacing = m_facetSpacing;
	cutParams.facetDepth = m_facetDepth;
	cutParams.facetMaxCut = m_facetMaxCut;
	cutParams.cleaveDepth = m_cleaveDepth;

	auto inputSettings = voxelUtils::BaseMeshBuilder::InputSettings{
		std::move( shapeSnapshot ), m_shapeTransform, std::move( occupancySnapshot ), std::move( dataTagSnapshot )
	};
	auto outputSettings = voxelUtils::BaseMeshBuilder::OutputSettings{
		m_components, m_lodLevels, m_packedTangents
	};

	// The persisted attribute bypasses the setter's clamp
	const uint32_t tessellation = std::clamp( m_tessellation, uint32_t( 1 ), voxelUtils::DualGridBuilder::s_maxTessellation );

	switch( m_method )
	{
	case Method::Simple:
		return std::make_unique<voxelUtils::SimpleBuilder>( std::move( inputSettings ), outputSettings );
	case Method::SurfaceNets:
		return std::make_unique<voxelUtils::SurfaceNetsBuilder>( std::move( inputSettings ), outputSettings, m_subdivision, tessellation, m_relaxIterations, cutParams );
	case Method::DualContouring:
		return std::make_unique<voxelUtils::DualContouringBuilder>( std::move( inputSettings ), outputSettings, m_subdivision, tessellation, m_relaxIterations, cutParams );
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