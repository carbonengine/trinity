// Copyright © 2026 CCP ehf.

#pragma once

#include <set>
#include <vector>

class Tr2Painter;

/**
 * @brief The brick slots of one paint layer in the pool's buffer, and which painter's brick holds each. When every slot
 * is taken, a new brick evicts the first slot in eviction order. Used slots are kept in that order, so evicting, and
 * retiring slots whose paint died, cost O(log n).
 */
class Tr2PainterSlotPool
{
public:
	enum class Eviction
	{
		// The least recently painted slot goes first (stain)
		LEAST_RECENTLY_PAINTED,
		// The slot whose paint dies soonest goes first (alive); slots whose paint died are retired
		SOONEST_DEATH,
	};

	struct Owner
	{
		Tr2Painter* painter = nullptr;
		uint32_t brickKey = 0;
	};

	explicit Tr2PainterSlotPool( Eviction eviction );

	/**
	 * @brief Frees every slot, with a new capacity.
	 */
	void Reset( uint32_t capacity );

	/**
	 * @brief Takes a free slot for a brick, evicting the first slot in eviction order when none is free.
	 * @param evicted Set to the evicted slot's owner, which must drop it; painter null when nothing was evicted.
	 * @return The slot; NO_SLOT only when the capacity is 0.
	 */
	uint32_t Allocate( const Owner& owner, Owner& evicted );
	void Free( uint32_t slot );
	/**
	 * @brief Records that a slot's brick was painted.
	 * @param death The latest time any of the brick's paint lives until, for SOONEST_DEATH; a slot keeps the latest
	 * death it was given.
	 */
	void Painted( uint32_t slot, double death );
	/**
	 * @brief Frees the next slot whose paint died by the given time (SOONEST_DEATH).
	 * @param owner Set to its owner, which must drop it.
	 * @return False when no slot's paint has died.
	 */
	bool TakeDead( double now, Owner& owner );
	/**
	 * @brief Moves every death by the given seconds, after the clock was rebased (SOONEST_DEATH).
	 */
	void ShiftDeaths( double seconds );

	uint32_t GetCapacity() const;
	uint32_t GetUsedCount() const;

private:
	void Order( uint32_t slot, double priority );

	Eviction m_eviction;
	std::vector<Owner> m_owners;
	// Per used slot, where it is in eviction order: the time painted in paint stamps (LEAST_RECENTLY_PAINTED), or the
	// latest death (SOONEST_DEATH)
	std::vector<double> m_priority;
	// Used slots, lowest priority (first to go) first
	std::set<std::pair<double, uint32_t>> m_order;
	// Free slots, the next to use last
	std::vector<uint32_t> m_free;
	// Counts paints, for LEAST_RECENTLY_PAINTED
	double m_paintStamp = 0.0;
};
