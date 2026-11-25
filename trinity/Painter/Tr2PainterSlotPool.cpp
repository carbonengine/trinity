// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PainterSlotPool.h"
#include "Tr2PainterLayout.h"

using Tr2PainterLayout::NO_SLOT;

Tr2PainterSlotPool::Tr2PainterSlotPool( Eviction eviction ) :
	m_eviction( eviction )
{
}

void Tr2PainterSlotPool::Reset( uint32_t capacity )
{
	m_owners.assign( capacity, Owner() );
	m_priority.assign( capacity, 0.0 );
	m_order.clear();
	m_free.resize( capacity );
	for( uint32_t i = 0; i < capacity; ++i )
	{
		// Popped from the back, so slot 0 is used first
		m_free[i] = capacity - 1 - i;
	}
	m_paintStamp = 0.0;
}

void Tr2PainterSlotPool::Order( uint32_t slot, double priority )
{
	auto node = m_order.extract( { m_priority[slot], slot } );
	m_priority[slot] = priority;
	if( node )
	{
		node.value().first = priority;
		m_order.insert( std::move( node ) );
	}
	else
	{
		m_order.emplace( priority, slot );
	}
}

uint32_t Tr2PainterSlotPool::Allocate( const Owner& owner, Owner& evicted )
{
	evicted = Owner();
	if( m_free.empty() )
	{
		if( m_order.empty() )
		{
			return NO_SLOT;
		}
		auto victim = m_order.begin()->second;
		evicted = m_owners[victim];
		Free( victim );
	}
	auto slot = m_free.back();
	m_free.pop_back();
	m_owners[slot] = owner;
	// A new slot is the most recently painted, or dies whenever its first paint says
	Order( slot, m_eviction == Eviction::SOONEST_DEATH ? -std::numeric_limits<double>::infinity() : ++m_paintStamp );
	return slot;
}

void Tr2PainterSlotPool::Free( uint32_t slot )
{
	if( slot >= m_owners.size() || !m_owners[slot].painter )
	{
		return;
	}
	m_order.erase( { m_priority[slot], slot } );
	m_owners[slot] = Owner();
	m_free.push_back( slot );
}

void Tr2PainterSlotPool::Painted( uint32_t slot, double death )
{
	if( slot >= m_owners.size() || !m_owners[slot].painter )
	{
		return;
	}
	Order( slot, m_eviction == Eviction::SOONEST_DEATH ? std::max( m_priority[slot], death ) : ++m_paintStamp );
}

bool Tr2PainterSlotPool::TakeDead( double now, Owner& owner )
{
	if( m_eviction != Eviction::SOONEST_DEATH || m_order.empty() || m_order.begin()->first > now )
	{
		return false;
	}
	auto slot = m_order.begin()->second;
	owner = m_owners[slot];
	Free( slot );
	return true;
}

void Tr2PainterSlotPool::ShiftDeaths( double seconds )
{
	if( m_eviction != Eviction::SOONEST_DEATH )
	{
		return;
	}
	// Every death moves the same, so the order holds; the set is keyed by priority, so it is rebuilt
	m_order.clear();
	for( uint32_t slot = 0; slot < m_owners.size(); ++slot )
	{
		m_priority[slot] += seconds;
		if( m_owners[slot].painter )
		{
			m_order.emplace( m_priority[slot], slot );
		}
	}
}

uint32_t Tr2PainterSlotPool::GetCapacity() const
{
	return uint32_t( m_owners.size() );
}

uint32_t Tr2PainterSlotPool::GetUsedCount() const
{
	return uint32_t( m_owners.size() - m_free.size() );
}
