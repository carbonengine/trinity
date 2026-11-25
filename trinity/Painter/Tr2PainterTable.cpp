// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterTable.h"
#include "Tr2PainterPool.h"

using namespace Tr2PainterLayout;

Tr2PainterTable::~Tr2PainterTable()
{
	ReleaseRange();
}

void Tr2PainterTable::Reset( uint32_t entryCount )
{
	ReleaseRange();
	m_entries.assign( entryCount, 0u );
	m_dirty = true;
	m_rangeFailed = false;
}

uint32_t Tr2PainterTable::GetPage( uint32_t top ) const
{
	return TopEntryPage( m_entries[top] );
}

uint32_t Tr2PainterTable::AcquirePage( uint32_t top )
{
	auto& pool = Tr2PainterPool::Get();
	// A coarse block holds its page, so an entry without a page has no coarse block either
	auto page = GetPage( top );
	if( page == NO_SLOT )
	{
		page = pool.AllocatePage();
		if( page == NO_SLOT )
		{
			return NO_SLOT;
		}
		m_entries[top] = PackTopEntry( page, NO_SLOT );
		m_dirty = true;
	}
	pool.AddPageRef( page );
	return page;
}

void Tr2PainterTable::ReleasePage( uint32_t top )
{
	auto page = GetPage( top );
	if( page != NO_SLOT && Tr2PainterPool::Get().ReleasePageRef( page ) )
	{
		m_entries[top] = 0;
		m_dirty = true;
	}
}

void Tr2PainterTable::SetCoarseBlock( uint32_t top, uint32_t block )
{
	auto entry = PackTopEntry( GetPage( top ), block );
	if( entry != m_entries[top] )
	{
		m_entries[top] = entry;
		m_dirty = true;
	}
}

void Tr2PainterTable::AcquireRange()
{
	if( m_offset != NO_SLOT )
	{
		return;
	}
	auto words = uint32_t( PAINTER_HEADER_WORDS + m_entries.size() );
	m_offset = Tr2PainterPool::Get().AllocateTable( words );
	if( m_offset == NO_SLOT )
	{
		if( !m_rangeFailed )
		{
			CCP_LOGERR( "Tr2Painter: the painter pool's table region has no room for a %u-word table; its paint won't show until there is. Raise tableWords with SetCapacities, or use a larger texelSize", words );
			m_rangeFailed = true;
		}
		return;
	}
	m_words = words;
	m_rangeFailed = false;
	m_uploaded = false;
	m_dirty = true;
}

void Tr2PainterTable::ReleaseRange()
{
	if( m_offset == NO_SLOT )
	{
		return;
	}
	Tr2PainterPool::Get().FreeTable( m_offset, m_words );
	m_offset = NO_SLOT;
	m_uploaded = false;
}

void Tr2PainterTable::Upload( const uint32_t ( &header )[PAINTER_HEADER_WORDS] )
{
	if( !m_dirty || m_offset == NO_SLOT )
	{
		return;
	}
	auto& pool = Tr2PainterPool::Get();
	// Uploaded once the buffer exists. Header and entries are contiguous, so they go as one region.
	if( !pool.Upload( m_offset, PAINTER_HEADER_WORDS, header ) ||
		!pool.Upload( m_offset + PAINTER_HEADER_WORDS, uint32_t( m_entries.size() ), m_entries.data() ) )
	{
		return;
	}
	m_uploaded = true;
	m_dirty = false;
}

void Tr2PainterTable::UploadClock( uint32_t clockBits )
{
	if( m_uploaded )
	{
		Tr2PainterPool::Get().Upload( m_offset + PAINTER_HEADER_CLOCK, 1, &clockBits );
	}
}

void Tr2PainterTable::MarkDirty()
{
	m_dirty = true;
}

bool Tr2PainterTable::IsDirty() const
{
	return m_dirty;
}

void Tr2PainterTable::OnBufferReleased()
{
	m_uploaded = false;
	m_dirty = true;
}

void Tr2PainterTable::OnRangesReset()
{
	m_offset = NO_SLOT;
	m_uploaded = false;
	m_rangeFailed = false;
	m_dirty = true;
}

uint32_t Tr2PainterTable::GetBufferIndex() const
{
	return m_uploaded ? m_offset : 0;
}
