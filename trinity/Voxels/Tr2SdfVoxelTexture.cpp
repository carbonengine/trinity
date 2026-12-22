// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2SdfVoxelTexture.h"
#include "Tr2BackgroundWorker.h"


namespace
{

bool SameChannelIndex( int32_t a, int32_t b )
{
	return a == b || ( a < 0 && b < 0 );
}

}

struct Tr2SdfVoxelTexture::SdfBuild
{
	Tr2VoxelData::PayloadSnapshot shape;
	voxelUtils::SignedDistanceField::LinearTransform shapeTransform;
	Tr2VoxelData::PayloadSnapshot occupancy;
	Tr2SdfVoxelTexture::StorageFormat format = Tr2SdfVoxelTexture::StorageFormat::Float16;
	Tr2VoxelData::Dimensions dimensions;
	voxelUtils::SignedDistanceField::LinearTransform outputTransform;
	std::vector<uint8_t> textureData;
	Tr2SdfVoxelTexture* owner = nullptr;
	std::atomic<bool> cancel = false;
};

Tr2SdfVoxelTexture::Tr2SdfVoxelTexture( IRoot* )
{
}

Tr2SdfVoxelTexture::~Tr2SdfVoxelTexture()
{
	CancelBuild();
}

bool Tr2SdfVoxelTexture::Initialize()
{
	if( m_voxelData )
	{
		m_voxelData->m_onDataChanged.RegisterListener<Tr2SdfVoxelTexture, &Tr2SdfVoxelTexture::OnVoxelDataChanged>( this );
	}
	RebuildTexture();
	return true;
}

bool Tr2SdfVoxelTexture::OnModified( Be::Var* )
{
	RebuildTexture();
	return true;
}

Tr2TextureAL* Tr2SdfVoxelTexture::GetTexture()
{
	return &m_texture;
}

Tr2SdfVoxelTexture::OnTextureChangeEvent& Tr2SdfVoxelTexture::OnTextureChange()
{
	return m_onTextureChange;
}

void Tr2SdfVoxelTexture::SetVoxelData( Tr2VoxelData* voxelData )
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
		m_voxelData->m_onDataChanged.RegisterListener<Tr2SdfVoxelTexture, &Tr2SdfVoxelTexture::OnVoxelDataChanged>( this );
	}
	RebuildTexture();
}

IRootPtr Tr2SdfVoxelTexture::GetVoxelData() const
{
	return m_voxelData.p;
}

int32_t Tr2SdfVoxelTexture::GetShapeChannelIndex() const
{
	return m_shapeChannelIndex;
}

void Tr2SdfVoxelTexture::SetShapeChannelIndex( int32_t channelIndex )
{
	if( m_shapeChannelIndex == channelIndex )
	{
		return;
	}
	m_shapeChannelIndex = channelIndex;
	RebuildTexture();
}

float Tr2SdfVoxelTexture::GetShapeChannelScale() const
{
	return m_shapeTransform.scale;
}
void Tr2SdfVoxelTexture::SetShapeChannelScale( float scale )
{
	if( m_shapeTransform.scale == scale )
	{
		return;
	}
	m_shapeTransform.scale = scale;
	RebuildTexture();
}

float Tr2SdfVoxelTexture::GetShapeChannelOffset() const
{
	return m_shapeTransform.offset;
}
void Tr2SdfVoxelTexture::SetShapeChannelOffset( float offset )
{
	if( m_shapeTransform.offset == offset )
	{
		return;
	}
	m_shapeTransform.offset = offset;
	RebuildTexture();
}

int32_t Tr2SdfVoxelTexture::GetOccupancyChannelIndex() const
{
	return m_occupancyChannelIndex;
}

void Tr2SdfVoxelTexture::SetOccupancyChannelIndex( int32_t channelIndex )
{
	if( m_occupancyChannelIndex == channelIndex )
	{
		return;
	}
	m_occupancyChannelIndex = channelIndex;
	RebuildTexture();
}

Tr2SdfVoxelTexture::StorageFormat Tr2SdfVoxelTexture::GetStorageFormat() const
{
	return m_storageFormat;
}

void Tr2SdfVoxelTexture::SetStorageFormat( StorageFormat format )
{
	if( m_storageFormat == format )
	{
		return;
	}
	m_storageFormat = format;
	RebuildTexture();
}

float Tr2SdfVoxelTexture::GetOutputScale() const
{
	return m_outputTransform.scale;
}

void Tr2SdfVoxelTexture::SetOutputScale( float scale )
{
	if( m_outputTransform.scale == scale )
	{
		return;
	}
	m_outputTransform.scale = scale;
	RebuildTexture();
}

float Tr2SdfVoxelTexture::GetOutputOffset() const
{
	return m_outputTransform.offset;
}

void Tr2SdfVoxelTexture::SetOutputOffset( float offset )
{
	if( m_outputTransform.offset == offset )
	{
		return;
	}
	m_outputTransform.offset = offset;
	RebuildTexture();
}

bool Tr2SdfVoxelTexture::IsValid() const
{
	return m_texture.IsValid();
}

uint32_t Tr2SdfVoxelTexture::GetWidth() const
{
	return m_texture.GetWidth();
}

uint32_t Tr2SdfVoxelTexture::GetHeight() const
{
	return m_texture.GetHeight();
}

uint32_t Tr2SdfVoxelTexture::GetDepth() const
{
	return m_texture.GetDepth();
}

uint32_t Tr2SdfVoxelTexture::GetMipCount() const
{
	return m_texture.GetMipCount();
}

Tr2RenderContextEnum::PixelFormat Tr2SdfVoxelTexture::GetFormat() const
{
	return m_texture.GetFormat();
}

Tr2RenderContextEnum::TextureType Tr2SdfVoxelTexture::GetType() const
{
	return m_texture.GetType();
}

BlueStdResult Tr2SdfVoxelTexture::Create( Be::Optional<Tr2VoxelData*> voxelData, Be::Optional<int32_t> shapeChannelIndex, Be::Optional<float> shapeChannelScale, Be::Optional<float> shapeChannelOffset, Be::Optional<int32_t> occupancyChannelIndex )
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
		m_voxelData->m_onDataChanged.RegisterListener<Tr2SdfVoxelTexture, &Tr2SdfVoxelTexture::OnVoxelDataChanged>( this );
	}
	m_shapeTransform.scale = shapeChannelScale.IsAssigned() ? shapeChannelScale.GetValue() : 1.0f;
	m_shapeTransform.offset = shapeChannelOffset.IsAssigned() ? shapeChannelOffset.GetValue() : 0.0f;
	RebuildTexture();
	return {};
}


void Tr2SdfVoxelTexture::LockBuild()
{
	++m_buildLock;
}

void Tr2SdfVoxelTexture::UnlockBuild()
{
	CCP_ASSERT_M( m_buildLock > 0, "UnlockBuild called without matching LockBuild" );
	--m_buildLock;
	if( m_buildLock == 0 && m_rebuildPending )
	{
		m_rebuildPending = false;
		RebuildTexture();
	}
}


void Tr2SdfVoxelTexture::RebuildTexture()
{
	if( m_buildLock > 0 )
	{
		m_rebuildPending = true;
		return;
	}
	auto invalidateTexture = [this]() {
		CancelBuild();
		if( m_texture.IsValid() )
		{
			m_texture = {};
			m_onTextureChange.Broadcast();
		}
	};
	if( !m_voxelData )
	{
		invalidateTexture();
		return;
	}

	auto shapeSnapshot = m_voxelData->GetPayloadSnapshot( m_shapeChannelIndex );
	if( shapeSnapshot.m_data && !voxelUtils::SignedDistanceField::IsValidSdfChannelType( shapeSnapshot.m_type ) )
	{
		invalidateTexture();
		return;
	}
	auto occupancySnapshot = m_voxelData->GetPayloadSnapshot( m_occupancyChannelIndex );
	if( occupancySnapshot.m_data && !voxelUtils::SignedDistanceField::IsValidOccupancyChannelType( occupancySnapshot.m_type ) )
	{
		invalidateTexture();
		return;
	}
	if( !shapeSnapshot.m_data && !occupancySnapshot.m_data )
	{
		invalidateTexture();
		return;
	}

	CancelBuild();

	m_build = new SdfBuild();
	m_build->shape = std::move( shapeSnapshot );
	m_build->shapeTransform = m_shapeTransform;
	m_build->occupancy = std::move( occupancySnapshot );
	m_build->format = m_storageFormat;
	m_build->dimensions = m_voxelData->GetDimensions();
	m_build->outputTransform = m_outputTransform;
	m_build->owner = this;

	Tr2BackgroundWorker::Instance().Add( &Tr2SdfVoxelTexture::Build, m_build, IBlueCallbackMan::BCBF_NONE, nullptr );
}

void Tr2SdfVoxelTexture::ReleaseResources( TriStorage s )
{
	if( ( s & TRISTORAGE_MANAGEDMEMORY ) )
	{
		CancelBuild();
		m_texture = {};
	}
}

bool Tr2SdfVoxelTexture::OnPrepareResources()
{
	if( !m_texture.IsValid() && !m_build )
	{
		RebuildTexture();
	}
	return true;
}

void Tr2SdfVoxelTexture::Build( void* ctx )
{
	auto build = static_cast<SdfBuild*>( ctx );
	if( build->cancel )
	{
		delete build;
		return;
	}
	std::unique_ptr<voxelUtils::SignedDistanceField> sdf;
	if( build->shape )
	{
		sdf = std::make_unique<voxelUtils::SignedDistanceField>( build->shape, build->shapeTransform, build->cancel );

		if( build->occupancy )
		{
			voxelUtils::SignedDistanceField occupancySdf( build->occupancy, build->cancel );
			sdf->Max( occupancySdf );
		}
	}
	else
	{
		sdf = std::make_unique<voxelUtils::SignedDistanceField>( build->occupancy, build->cancel );
	}
	if( build->cancel )
	{
		delete build;
		return;
	}

	auto populateTextureData = [build, &sdf]( uint32_t bpp, auto convert ) {
		build->textureData.reserve( build->dimensions.width * build->dimensions.height * build->dimensions.depth * bpp );
		for( int32_t z = 0; z < static_cast<int32_t>( build->dimensions.depth ); ++z )
		{
			for( int32_t y = 0; y < static_cast<int32_t>( build->dimensions.height ); ++y )
			{
				for( int32_t x = 0; x < static_cast<int32_t>( build->dimensions.width ); ++x )
				{
					auto value = convert( build->outputTransform.Apply( sdf->GetValue( x, y, z ) ) );
					build->textureData.insert( build->textureData.end(), reinterpret_cast<uint8_t*>( &value ), reinterpret_cast<uint8_t*>( &value ) + sizeof( value ) );
				}
			}
		}
	};

	switch( build->format )
	{
	case Tr2SdfVoxelTexture::StorageFormat::Int8Norm:
		populateTextureData( 1, []( float value ) {
			return static_cast<int8_t>( std::round( std::clamp( value, -1.0f, 1.0f ) * float( std::numeric_limits<int8_t>::max() ) ) );
		} );
		break;
	case Tr2SdfVoxelTexture::StorageFormat::Int16Norm:
		populateTextureData( 2, []( float value ) {
			return static_cast<int16_t>( std::round( std::clamp( value, -1.0f, 1.0f ) * float( std::numeric_limits<int16_t>::max() ) ) );
		} );
		break;
	case Tr2SdfVoxelTexture::StorageFormat::Float16:
		populateTextureData( 2, []( float value ) {
			return DirectX::PackedVector::XMConvertFloatToHalf( value );
		} );
		break;
	case Tr2SdfVoxelTexture::StorageFormat::Float32:
		populateTextureData( 4, []( float value ) {
			return value;
		} );
		break;
	}
	if( build->cancel )
	{
		delete build;
		return;
	}
	BeResMan->AddToQueue( BRMQ_MAIN, &Tr2SdfVoxelTexture::Prepare, build, IBlueCallbackMan::BCBF_NONE, nullptr );
}

void Tr2SdfVoxelTexture::Prepare( void* ctx )
{
	auto build = static_cast<SdfBuild*>( ctx );
	if( build->cancel )
	{
		delete build;
		return;
	}
	build->owner->m_build = nullptr;

	Tr2RenderContextEnum::PixelFormat pixelFormat;
	uint32_t bpp = 0;
	switch( build->format )
	{
	case Tr2SdfVoxelTexture::StorageFormat::Int8Norm:
		pixelFormat = Tr2RenderContextEnum::PIXEL_FORMAT_R8_SNORM;
		bpp = 1;
		break;
	case Tr2SdfVoxelTexture::StorageFormat::Int16Norm:
		pixelFormat = Tr2RenderContextEnum::PIXEL_FORMAT_R16_SNORM;
		bpp = 2;
		break;
	case Tr2SdfVoxelTexture::StorageFormat::Float16:
		pixelFormat = Tr2RenderContextEnum::PIXEL_FORMAT_R16_FLOAT;
		bpp = 2;
		break;
	case Tr2SdfVoxelTexture::StorageFormat::Float32:
		pixelFormat = Tr2RenderContextEnum::PIXEL_FORMAT_R32_FLOAT;
		bpp = 4;
		break;
	}
	Tr2SubresourceData initialData = { build->textureData.data(), build->dimensions.width * bpp, build->dimensions.height * build->dimensions.width * bpp };
	USE_MAIN_THREAD_RENDER_CONTEXT();
	build->owner->m_texture.Create(
		Tr2BitmapDimensions( ImageIO::TEX_TYPE_3D, pixelFormat, build->dimensions.width, build->dimensions.height, build->dimensions.depth, 1, 1 ),
		Tr2GpuUsage::SHADER_RESOURCE,
		Tr2CpuUsage::READ,
		&initialData,
		renderContext );
	build->owner->m_onTextureChange.Broadcast();
	delete build;
}

void Tr2SdfVoxelTexture::CancelBuild()
{
	if( m_build )
	{
		m_build->cancel = true;
		m_build = nullptr;
	}
}

void Tr2SdfVoxelTexture::OnVoxelDataChanged( Tr2VoxelData::ModifiedChannels modifiedChannels )
{
	if( modifiedChannels.IsChannelModified( m_shapeChannelIndex ) || modifiedChannels.IsChannelModified( m_occupancyChannelIndex ) )
	{
		RebuildTexture();
	}
}
