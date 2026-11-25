// Copyright © 2026 CCP ehf.

#pragma once

#include "Tr2PainterLayout.h"

#include <vector>

/**
 * @brief A painter's table in the pool's buffer: its header, then its top-level table, one entry per page of its brick
 * grid naming the pool page that holds the page's entries and the pool coarse block that holds its corners' stain
 * (Tr2PainterLayout::PackTopEntry). Shaders start every lookup here, at the painter's buffer index.
 *
 * The table holds a pool reference on an entry's page for every brick and coarse block that uses it, and empties the
 * entry once the pool frees the page. It takes a range of the pool's table region once the painter has paint, and
 * uploads itself whole when an entry changed.
 */
class Tr2PainterTable
{
public:
	Tr2PainterTable() = default;
	~Tr2PainterTable();

	Tr2PainterTable( const Tr2PainterTable& ) = delete;
	Tr2PainterTable& operator=( const Tr2PainterTable& ) = delete;

	/**
	 * @brief Gives back the range, and starts over with all entries empty. Every page reference must have been
	 * released.
	 */
	void Reset( uint32_t entryCount );

	/**
	 * @brief The page an entry points at; NO_SLOT for none.
	 */
	uint32_t GetPage( uint32_t top ) const;
	/**
	 * @brief Takes a reference on an entry's page, taking a page from the pool when it has none.
	 * @return The page; NO_SLOT when the pool's pages are all in use.
	 */
	uint32_t AcquirePage( uint32_t top );
	/**
	 * @brief Drops a reference on an entry's page; the entry empties when that was the last.
	 */
	void ReleasePage( uint32_t top );
	/**
	 * @brief Points an entry with a page at a coarse block; NO_SLOT for none.
	 */
	void SetCoarseBlock( uint32_t top, uint32_t block );

	/**
	 * @brief Takes a range of the pool's table region, when it has none. A painter needs one once it has paint; one that
	 * doesn't fit logs once, and tries again on the next call.
	 */
	void AcquireRange();
	/**
	 * @brief Gives the range back to the pool.
	 */
	void ReleaseRange();
	/**
	 * @brief Uploads the header and every entry when an entry changed, or the GPU copy was lost, and there is a range.
	 */
	void Upload( const uint32_t ( &header )[Tr2PainterLayout::PAINTER_HEADER_WORDS] );
	/**
	 * @brief Uploads the header's clock word, when the table is on the GPU.
	 */
	void UploadClock( uint32_t clockBits );
	/**
	 * @brief Uploads everything again on the next Upload.
	 */
	void MarkDirty();
	bool IsDirty() const;

	/**
	 * @brief The pool dropped its buffer: nothing of the table is on the GPU until the next upload.
	 */
	void OnBufferReleased();
	/**
	 * @brief The pool reset its table region: forget the range without giving it back.
	 */
	void OnRangesReset();

	/**
	 * @brief Where the table starts in the buffer, once it is on the GPU; 0 before.
	 */
	uint32_t GetBufferIndex() const;

private:
	std::vector<uint32_t> m_entries;
	// Every entry and the header need uploading
	bool m_dirty = false;
	// The range of the pool's table region holding the header and entries; NO_SLOT when none
	uint32_t m_offset = Tr2PainterLayout::NO_SLOT;
	// Size of that range in words
	uint32_t m_words = 0;
	// The table is on the GPU at m_offset
	bool m_uploaded = false;
	// The table region had no room; logged once until a range is taken
	bool m_rangeFailed = false;
};
