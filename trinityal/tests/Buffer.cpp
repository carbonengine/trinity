// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "WithValidRenderContextFixture.h"

struct Buffer : public WithValidRenderContext
{
};

namespace
{
// Reads the buffer back and checks its first count words
void ExpectBufferWords( Tr2BufferAL& buffer, const uint32_t* expected, uint32_t count, Tr2RenderContextAL& renderContext )
{
	const uint32_t* locked;
	ASSERT_HRESULT_SUCCEEDED( buffer.MapForReading( locked, renderContext ) );
#if TRINITY_PLATFORM == TRINITY_DIRECTX11 || TRINITY_PLATFORM == TRINITY_DIRECTX12
	for( uint32_t i = 0; i < count; ++i )
	{
		EXPECT_EQ( expected[i], locked[i] ) << "word " << i;
	}
#endif
	buffer.UnmapForReading( renderContext );
}

// Updates a buffer holding 0-7 with two runs from one block of data, and a later region overlapping the second, which wins
void ExpectRegionsUpdated( Tr2CpuUsage::Type cpuUsage, Tr2PrimaryRenderContextAL& renderContext )
{
	Tr2BufferAL buffer;
	uint32_t initial[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 8, Tr2GpuUsage::SHADER_RESOURCE, cpuUsage, initial, renderContext ) );

	uint32_t data[5] = { 100, 101, 102, 103, 200 };
	Tr2BufferRegionAL regions[] = {
		{ 1 * sizeof( uint32_t ), 0 * sizeof( uint32_t ), 2 * sizeof( uint32_t ) },
		{ 5 * sizeof( uint32_t ), 2 * sizeof( uint32_t ), 2 * sizeof( uint32_t ) },
		{ 6 * sizeof( uint32_t ), 4 * sizeof( uint32_t ), 1 * sizeof( uint32_t ) },
	};
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBufferRegions( regions, 3, data, sizeof( data ), renderContext ) );

	uint32_t expected[8] = { 0, 100, 101, 3, 4, 102, 200, 7 };
	ExpectBufferWords( buffer, expected, 8, renderContext );
}
}

TEST_F( Buffer, BufferIsInvalidBeforeCreation )
{
	Tr2BufferAL buffer;
	EXPECT_FALSE( buffer.IsValid() );
}

TEST_F( Buffer, CreatingImmutableBufferWithoutInitialDataFails )
{
	Tr2BufferAL buffer;
	ASSERT_HRESULT_FAILED( buffer.Create( 1, 128, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, nullptr, *renderContext ) );
}

TEST_F( Buffer, BufferIsValidAfterCreation )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	float data[4] = { 0 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, data, *renderContext ) );
	EXPECT_TRUE( buffer.IsValid() );
}

TEST_F( Buffer, BufferReportsCorrectSize )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	float data[4] = { 0 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, data, *renderContext ) );
	EXPECT_EQ( sizeof( data ), buffer.GetSize() );
}

TEST_F( Buffer, BufferEqualsItself )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	float data[4] = { 0 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, data, *renderContext ) );
	EXPECT_TRUE( buffer == buffer );
}

TEST_F( Buffer, DifferentBuffersAreNotEqual )
{
	ENSURE_GPU_OR_SKIP
	float data[4] = { 0 };
	Tr2BufferAL buffer1;
	ASSERT_HRESULT_SUCCEEDED( buffer1.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, data, *renderContext ) );
	Tr2BufferAL buffer2;
	ASSERT_HRESULT_SUCCEEDED( buffer2.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, data, *renderContext ) );

	EXPECT_FALSE( buffer1 == buffer2 );
}

TEST_F( Buffer, ReadingInvalidBufferFails )
{
	Tr2BufferAL buffer;
	const void* data;
	ASSERT_HRESULT_FAILED( buffer.MapForReading( data, *renderContext ) );
}

TEST_F( Buffer, WritingInvalidBufferFails )
{
	Tr2BufferAL buffer;
	void* data;
	ASSERT_HRESULT_FAILED( buffer.MapForWriting( data, *renderContext ) );
}

TEST_F( Buffer, UpdatingInvalidBufferFails )
{
	Tr2BufferAL buffer;
	float data;
	ASSERT_HRESULT_FAILED( buffer.UpdateBuffer( 0, sizeof( float ), &data, *renderContext ) );
}

TEST_F( Buffer, CanLockReadableBufferForReading )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	float data[4] = { 1, 2, 3, 4 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::READ, data, *renderContext ) );

	const float* locked;
	ASSERT_HRESULT_SUCCEEDED( buffer.MapForReading( locked, *renderContext ) );
#if TRINITY_PLATFORM != TRINITY_STUB
	EXPECT_EQ( 1, locked[0] );
	EXPECT_EQ( 2, locked[1] );
	EXPECT_EQ( 3, locked[2] );
	EXPECT_EQ( 4, locked[3] );
#endif
	buffer.UnmapForReading( *renderContext );
}

TEST_F( Buffer, LockingNonReadableBufferForReadingFails )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	float data[4] = { 0 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::NONE, data, *renderContext ) );

	const float* locked;
	EXPECT_HRESULT_FAILED( buffer.MapForReading( locked, *renderContext ) );
	buffer.UnmapForReading( *renderContext );
}

TEST_F( Buffer, CanLockWriteableBufferForWriting )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );

	float* locked;
	ASSERT_HRESULT_SUCCEEDED( buffer.MapForWriting( locked, *renderContext ) );
	buffer.UnmapForWriting( *renderContext );
}

TEST_F( Buffer, LockingNonWriteableBufferForWritingFails )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	float data[4] = { 0 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::READ, data, *renderContext ) );

	float* locked;
	EXPECT_HRESULT_FAILED( buffer.MapForWriting( locked, *renderContext ) );
	buffer.UnmapForWriting( *renderContext );
}

TEST_F( Buffer, CanLockDynamicBufferForWriting )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE_OFTEN, nullptr, *renderContext ) );

	float* locked;
	ASSERT_HRESULT_SUCCEEDED( buffer.MapForWriting( locked, *renderContext ) );
	buffer.UnmapForWriting( *renderContext );
}

TEST_F( Buffer, CanLockDynamicBufferForWritingWithoutSynchronization )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE_OFTEN | Tr2CpuUsage::NON_SYNCRONIZED_WRITE, nullptr, *renderContext ) );

	float* locked;
	ASSERT_HRESULT_SUCCEEDED( buffer.MapForWriting( locked, *renderContext ) );
	buffer.UnmapForWriting( *renderContext );
}

TEST_F( Buffer, CanUpdateBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( float ), 4, Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );

	float data = 0;
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBuffer( 0, sizeof( data ), &data, *renderContext ) );
}

TEST_F( Buffer, CanUpdateBufferAtOffset )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	uint32_t initial[4] = { 0, 1, 2, 3 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE | Tr2CpuUsage::READ, initial, *renderContext ) );

	uint32_t data[2] = { 100, 101 };
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBuffer( 1 * sizeof( uint32_t ), sizeof( data ), data, *renderContext ) );

	uint32_t expected[4] = { 0, 100, 101, 3 };
	ExpectBufferWords( buffer, expected, 4, *renderContext );
}

TEST_F( Buffer, UpdatingZeroBytesSucceeds )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBuffer( 0, 0, nullptr, *renderContext ) );
}

TEST_F( Buffer, UpdatingPastBufferEndFails )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );

	uint32_t data[2] = { 0 };
	EXPECT_EQ( E_INVALIDARG, HRESULT( buffer.UpdateBuffer( 3 * sizeof( uint32_t ), sizeof( data ), data, *renderContext ) ) );
}

TEST_F( Buffer, UpdatingNonWritableBufferFails )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	uint32_t initial[4] = { 0 };
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::READ, initial, *renderContext ) );

	uint32_t data = 0;
	EXPECT_EQ( E_INVALIDCALL, HRESULT( buffer.UpdateBuffer( 0, sizeof( data ), &data, *renderContext ) ) );
}

TEST_F( Buffer, UpdatingRegionsOfInvalidBufferFails )
{
	Tr2BufferAL buffer;
	uint32_t data = 0;
	Tr2BufferRegionAL region = { 0, 0, sizeof( data ) };
	ASSERT_HRESULT_FAILED( buffer.UpdateBufferRegions( &region, 1, &data, sizeof( data ), *renderContext ) );
}

TEST_F( Buffer, UpdatingRegionsOutsideBufferOrDataFails )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );

	uint32_t data[2] = { 0 };
	Tr2BufferRegionAL pastBufferEnd = { 12, 0, 8 };
	EXPECT_EQ( E_INVALIDARG, HRESULT( buffer.UpdateBufferRegions( &pastBufferEnd, 1, data, sizeof( data ), *renderContext ) ) );
	Tr2BufferRegionAL pastDataEnd = { 0, 4, 8 };
	EXPECT_EQ( E_INVALIDARG, HRESULT( buffer.UpdateBufferRegions( &pastDataEnd, 1, data, sizeof( data ), *renderContext ) ) );
}

TEST_F( Buffer, UpdatingEmptyRegionFails )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );

	uint32_t data = 0;
	Tr2BufferRegionAL regions[] = { { 0, 0, sizeof( data ) }, { 4, 0, 0 } };
	EXPECT_EQ( E_INVALIDARG, HRESULT( buffer.UpdateBufferRegions( regions, 2, &data, sizeof( data ), *renderContext ) ) );
}

TEST_F( Buffer, UpdatingNoRegionsSucceeds )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBufferRegions( nullptr, 0, nullptr, 0, *renderContext ) );
}

TEST_F( Buffer, CanUpdateBufferRegions )
{
	ENSURE_GPU_OR_SKIP
	// On DX12 the regions go through a scratch holding just the data, copied from their srcOffset
	ExpectRegionsUpdated( Tr2CpuUsage::WRITE | Tr2CpuUsage::READ, *renderContext );
}

TEST_F( Buffer, CanUpdateBufferRegionsWithoutSynchronization )
{
	ENSURE_GPU_OR_SKIP
	// On DX12 the regions go through a buffer-sized scratch, copied from their dstOffset
	ExpectRegionsUpdated( Tr2CpuUsage::WRITE | Tr2CpuUsage::NON_SYNCRONIZED_WRITE | Tr2CpuUsage::READ, *renderContext );
}

TEST_F( Buffer, CanCreate16BitIndexBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( 2, 4, Tr2GpuUsage::INDEX_BUFFER, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );
}

TEST_F( Buffer, CanCreate32BitIndexBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( 2, 4, Tr2GpuUsage::INDEX_BUFFER, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );
}

#if TRINITY_PLATFORM_SUPPORTS_BUFFER_SHADER_RESOURCES

TEST_F( Buffer, CanCreateStructuredShaderResourceBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( 64, 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );
}

TEST_F( Buffer, CanCreateTypedShaderResourceBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( Tr2RenderContextEnum::PIXEL_FORMAT_B8G8R8A8_UNORM, 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );
}

TEST_F( Buffer, CanCreateVertexBufferWithShaderResource )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( 64, 4, Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::VERTEX_BUFFER, Tr2CpuUsage::WRITE, nullptr, *renderContext ) );
}

TEST_F( Buffer, CanCreateDynamicSrvBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( 64, 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, nullptr, *renderContext ) );
}

TEST_F( Buffer, CanMapDynamicSrvBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( 64, 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, nullptr, *renderContext ) );
	void* data;
	ASSERT_HRESULT_SUCCEEDED( buffer.MapForWriting( data, *renderContext ) );
	buffer.UnmapForWriting( *renderContext );

	ASSERT_HRESULT_SUCCEEDED( buffer.MapForWriting( data, *renderContext ) );
	buffer.UnmapForWriting( *renderContext );
}

// WRITE_OFTEN buffers can't also be READ, so these only check that updates go through, twice to reuse staging memory

TEST_F( Buffer, CanUpdateDynamicSrvBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN, nullptr, *renderContext ) );

	uint32_t data[2] = { 100, 101 };
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBuffer( 1 * sizeof( uint32_t ), sizeof( data ), data, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBuffer( 1 * sizeof( uint32_t ), sizeof( data ), data, *renderContext ) );
}

TEST_F( Buffer, CanUpdateDynamicSrvBufferWithoutSynchronization )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( sizeof( uint32_t ), 4, Tr2GpuUsage::SHADER_RESOURCE, Tr2CpuUsage::WRITE_OFTEN | Tr2CpuUsage::NON_SYNCRONIZED_WRITE, nullptr, *renderContext ) );

	uint32_t data[2] = { 100, 101 };
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBuffer( 1 * sizeof( uint32_t ), sizeof( data ), data, *renderContext ) );
	ASSERT_HRESULT_SUCCEEDED( buffer.UpdateBuffer( 1 * sizeof( uint32_t ), sizeof( data ), data, *renderContext ) );
}

#if TRINITY_PLATFORM_SUPPORTS_UNORDERED_ACCESS


TEST_F( Buffer, CanCreateWritableShaderResourceBuffer )
{
	ENSURE_GPU_OR_SKIP
	Tr2BufferAL buffer;
	ASSERT_HRESULT_SUCCEEDED( buffer.Create( Tr2RenderContextEnum::PIXEL_FORMAT_R32_FLOAT, 4, Tr2GpuUsage::SHADER_RESOURCE | Tr2GpuUsage::UNORDERED_ACCESS, Tr2CpuUsage::NONE, nullptr, *renderContext ) );
}

#endif


#endif