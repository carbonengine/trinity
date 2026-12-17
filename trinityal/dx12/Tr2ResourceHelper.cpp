// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#if TRINITY_PLATFORM == TRINITY_DIRECTX12


#include "Tr2ResourceHelper.h"
#include "../include/Tr2BufferAL.h"
#include "Tr2PrimaryRenderContextDx12.h"
#include "Utilities.h"

namespace TrinityALImpl
{
Tr2ResourceHelper::Tr2ResourceHelper() :
	m_size( 0 ),
	m_defaultState( D3D12_RESOURCE_STATE_COMMON ),
	m_strategy( STATIC ),
	m_gpuResource(),
	m_mapped(),
	m_requiresImmediateBarriers( false )
{
}

ALResult Tr2ResourceHelper::Create( Strategy strategy, size_t size, D3D12_RESOURCE_FLAGS resourceFlags, D3D12_RESOURCE_STATES state, bool requiresImmediateBarriers, uint32_t initialDataCount, const D3D12_SUBRESOURCE_DATA* initialData, Tr2PrimaryRenderContextAL& renderContext )
{
	if( strategy != DYNAMIC )
	{
		CComPtr<ID3D12Resource> buffer, scratch;
		auto heap = HeapDesc( D3D12_HEAP_TYPE_DEFAULT );
		auto resourceDesc = BufferDesc( size, resourceFlags );
		auto initialState = initialDataCount ? D3D12_RESOURCE_STATE_COPY_DEST : state;
		CR_RETURN_HR( renderContext.m_device->CreateCommittedResource(
			&heap,
			D3D12_HEAP_FLAG_NONE,
			&resourceDesc,
			initialState,
			nullptr,
			IID_PPV_ARGS( &buffer ) ) );
		if( initialDataCount )
		{
			auto scratchHeap = HeapDesc( D3D12_HEAP_TYPE_UPLOAD );
			auto scratchDesc = BufferDesc( size );
			CR_RETURN_HR( renderContext.m_device->CreateCommittedResource(
				&scratchHeap,
				D3D12_HEAP_FLAG_NONE,
				&scratchDesc,
				D3D12_RESOURCE_STATE_GENERIC_READ,
				nullptr,
				IID_PPV_ARGS( &scratch ) ) );
			if( !UpdateSubresources(
					renderContext.m_commandList,
					buffer,
					scratch,
					0,
					0,
					initialDataCount,
					initialData ) )
			{
				return E_FAIL;
			}
			if( state != initialState )
			{
				renderContext.ResourceBarrierDx12( Transition( buffer, initialState, state ) );
				if( requiresImmediateBarriers )
				{
					renderContext.FlushBarriersDx12( buffer );
				}
			}
			if( strategy == STATIC )
			{
				RELEASE_LATER( &renderContext, scratch );
			}
			else
			{
				Resource r = { scratch, renderContext.GetRecordingFrameNumber(), nullptr, 0 };
				D3D12_RANGE readRange = { 0, 0 };
				CR_RETURN_HR( scratch->Map( 0, &readRange, &r.cpuAddress ) );

				m_resources.push_back( r );
			}
		}
		m_gpuResource.resource = buffer;
		m_gpuResource.frameIndex = renderContext.GetRecordingFrameNumber();
		m_gpuResource.cpuAddress = nullptr;
		m_gpuResource.gpuAddress = buffer->GetGPUVirtualAddress();
	}
	else
	{
		CComPtr<ID3D12Resource> buffer;
		auto heap = HeapDesc( D3D12_HEAP_TYPE_UPLOAD );
		auto resourceDesc = BufferDesc( size, resourceFlags );
		CR_RETURN_HR( renderContext.m_device->CreateCommittedResource(
			&heap,
			D3D12_HEAP_FLAG_NONE,
			&resourceDesc,
			state,
			nullptr,
			IID_PPV_ARGS( &buffer ) ) );
		Resource r = { buffer, renderContext.GetRecordingFrameNumber(), nullptr, buffer->GetGPUVirtualAddress() };
		D3D12_RANGE readRange = { 0, 0 };
		CR_RETURN_HR( buffer->Map( 0, &readRange, &r.cpuAddress ) );
		if( initialDataCount )
		{
			memcpy( r.cpuAddress, initialData[0].pData, size );
		}
		m_resources.push_back( r );
		m_gpuResource = r;
	}
	m_size = size;
	m_defaultState = state;
	m_strategy = strategy;
	m_requiresImmediateBarriers = requiresImmediateBarriers;
	return S_OK;
}

void Tr2ResourceHelper::Destroy( Tr2PrimaryRenderContextAL& renderContext )
{
	if( m_gpuResource.resource )
	{
		RELEASE_LATER( &renderContext, m_gpuResource.resource );
		m_gpuResource = Resource();
	}
	if( m_mapped.resource )
	{
		RELEASE_LATER( &renderContext, m_mapped.resource );
		m_mapped = Resource();
	}
	for( auto& resource : m_resources )
	{
		RELEASE_LATER( &renderContext, resource.resource );
	}
	m_resources.clear();
}

ALResult Tr2ResourceHelper::CreateScratch( Resource& resource, Tr2PrimaryRenderContextAL& renderContext, size_t size )
{
	CComPtr<ID3D12Resource> buffer;
	auto scratchHeap = HeapDesc( D3D12_HEAP_TYPE_UPLOAD );
	auto scratchDesc = BufferDesc( size );
	CR_RETURN_HR( renderContext.m_device->CreateCommittedResource(
		&scratchHeap,
		D3D12_HEAP_FLAG_NONE,
		&scratchDesc,
		m_strategy == DYNAMIC ? m_defaultState : D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS( &buffer ) ) );

	D3D12_RANGE readRange = { 0, 0 };
	CR_RETURN_HR( buffer->Map( 0, &readRange, &resource.cpuAddress ) );
	resource.resource = buffer;
	resource.frameIndex = renderContext.GetRecordingFrameNumber();
	resource.gpuAddress = buffer->GetGPUVirtualAddress();
	if( !m_name.empty() )
	{
		SetDebugName( buffer, m_name.c_str() );
	}
	return S_OK;
}

template <typename RecordCopies>
void Tr2ResourceHelper::CopyToGpuResource( Tr2RenderContextAL& renderContext, RecordCopies recordCopies )
{
	auto barrier = Transition( m_gpuResource.resource, m_defaultState, D3D12_RESOURCE_STATE_COPY_DEST );
	renderContext.ResourceBarrierDx12( barrier );
	renderContext.FlushBarriersDx12( m_gpuResource.resource );

	recordCopies();

	std::swap( barrier.Transition.StateAfter, barrier.Transition.StateBefore );
	renderContext.ResourceBarrierDx12( barrier );
	if( m_requiresImmediateBarriers )
	{
		renderContext.FlushBarriersDx12( m_gpuResource.resource );
	}
}

ALResult Tr2ResourceHelper::MapForWriting( void*& data, Tr2LockType::Type lockType, Tr2PrimaryRenderContextAL& renderContext )
{
	if( lockType == Tr2LockType::NON_SYNCHRONIZED )
	{
		if( m_strategy == DYNAMIC )
		{
			for( auto it = begin( m_resources ); it != end( m_resources ); ++it )
			{
				if( it->resource == m_gpuResource.resource )
				{
					it->frameIndex = renderContext.GetRecordingFrameNumber();
					break;
				}
			}
			m_mapped = m_gpuResource;
			data = m_mapped.cpuAddress;
			return S_OK;
		}
		else
		{
			if( m_resources.empty() )
			{
				FORWARD_HR( CreateScratch( m_mapped, renderContext ) );
				m_resources.push_back( m_mapped );
			}
			m_mapped = m_resources.front();
			data = m_mapped.cpuAddress;
			return S_OK;
		}
	}
	if( m_strategy == STATIC )
	{
		FORWARD_HR( CreateScratch( m_mapped, renderContext ) );
		data = m_mapped.cpuAddress;
		return S_OK;
	}
	else
	{
		auto completed = renderContext.GetRenderedFrameNumber();

		for( auto it = begin( m_resources ); it != end( m_resources ); ++it )
		{
			if( completed >= it->frameIndex )
			{
				it->frameIndex = renderContext.GetRecordingFrameNumber();
				m_mapped = *it;
				data = m_mapped.cpuAddress;
				return S_OK;
			}
		}

		FORWARD_HR( CreateScratch( m_mapped, renderContext ) );
		m_resources.push_back( m_mapped );
		data = m_mapped.cpuAddress;
		return S_OK;
	}
}

void Tr2ResourceHelper::UnmapForWriting( Tr2PrimaryRenderContextAL& renderContext )
{
	if( !m_mapped.resource )
	{
		return;
	}
	if( m_strategy == DYNAMIC )
	{
		m_gpuResource = m_mapped;
	}
	else
	{
		CopyToGpuResource( renderContext, [&]() {
			renderContext.m_commandList->CopyBufferRegion( m_gpuResource.resource, 0, m_mapped.resource, 0, m_size );
		} );
		if( m_strategy == STATIC )
		{
			RELEASE_LATER( renderContext.m_ownerDevice, m_mapped.resource );
		}
	}
	m_mapped = Resource();
}

ALResult Tr2ResourceHelper::UpdateBufferRegions( Tr2LockType::Type lockType, const Tr2BufferRegionAL* regions, uint32_t regionCount, Tr2RenderContextAL& renderContext )
{
	if( m_strategy == DYNAMIC )
	{
		return E_FAIL;
	}
	// Whichever scratch the regions go through, it is one staging allocation and one pair of barriers for all of them
	if( lockType == Tr2LockType::SYNCHRONIZED && m_strategy == STATIC )
	{
		// A scratch holding just the regions' data, back to back
		size_t scratchSize = 0;
		for( uint32_t i = 0; i < regionCount; ++i )
		{
			scratchSize += regions[i].size;
		}
		Resource scratch;
		FORWARD_HR( CreateScratch( scratch, *renderContext.m_ownerDevice, scratchSize ) );
		size_t writeOffset = 0;
		for( uint32_t i = 0; i < regionCount; ++i )
		{
			const auto& region = regions[i];
			memcpy( static_cast<uint8_t*>( scratch.cpuAddress ) + writeOffset, region.source, region.size );
			writeOffset += region.size;
		}

		// Overlapping regions copy different bytes to the same place here, and the later region wins only because
		// legacy ResourceBarrier makes every copy synchronous, with an implicit sync and flush after each one (D3D12
		// Enhanced Barriers spec, "Synchronous Copy, Discard and Resolve"). Enhanced barriers drop that: sequential
		// writes to one resource need a barrier between them.
		CopyToGpuResource( renderContext, [&]() {
			uint64_t readOffset = 0;
			for( uint32_t i = 0; i < regionCount; ++i )
			{
				const auto& region = regions[i];
				renderContext.m_commandList->CopyBufferRegion( m_gpuResource.resource, region.dstOffset, scratch.resource, readOffset, region.size );
				readOffset += region.size;
			}
		} );
		RELEASE_LATER( renderContext.m_ownerDevice, scratch.resource );
		return S_OK;
	}

	// The mapped scratch has the buffer's layout, so regions are written and copied at their dstOffset. Where regions
	// overlap, the later one has already won in the scratch, so the copies carry the same bytes and their order
	// doesn't matter.
	void* mapped = nullptr;
	FORWARD_HR( MapForWriting( mapped, lockType, *renderContext.m_ownerDevice ) );
	for( uint32_t i = 0; i < regionCount; ++i )
	{
		const auto& region = regions[i];
		memcpy( static_cast<uint8_t*>( mapped ) + region.dstOffset, region.source, region.size );
	}
	CopyToGpuResource( renderContext, [&]() {
		for( uint32_t i = 0; i < regionCount; ++i )
		{
			const auto& region = regions[i];
			renderContext.m_commandList->CopyBufferRegion( m_gpuResource.resource, region.dstOffset, m_mapped.resource, region.dstOffset, region.size );
		}
	} );
	m_mapped = Resource();
	return S_OK;
}

ID3D12Resource* Tr2ResourceHelper::GetResource() const
{
	return m_gpuResource.resource;
}

D3D12_GPU_VIRTUAL_ADDRESS Tr2ResourceHelper::GetGpuView() const
{
	return m_gpuResource.gpuAddress;
}

void Tr2ResourceHelper::SetName( const char* name )
{
	m_name = name;
	for( auto& r : m_resources )
	{
		SetDebugName( r.resource, name );
	}
	if( m_gpuResource.resource )
	{
		SetDebugName( m_gpuResource.resource, name );
	}
}

const std::string& Tr2ResourceHelper::GetName() const
{
	return m_name;
}
}

#endif