// Copyright © 2026 CCP ehf.

// The Splat pass of the painter (Tr2PainterPool): paints the stain of the frame's strokes into the bricks they
// reach. The buffer layout is in Painter.fxh.

RWStructuredBuffer<uint> PainterData;
#define PAINTER_WRITABLE
#include "../../../include/Carbon/SpaceScene/Painter.fxh"

static const uint PAINTER_NO_SLOT = 0xffffffff;
static const uint PAINTER_MAX_DISPATCH_GROUPS = 65535;
// A mask of every palette entry, bit n for entry n
static const uint PAINTER_STAIN_ALL_ENTRIES = 0xffff;
// A word of a segment list: the segment's index below PAINTER_LIST_ENTRY_SHIFT, and its palette entry from there up
static const uint PAINTER_LIST_ENTRY_SHIFT = 32 - PAINTER_STAIN_INDEX_BITS;
static const uint PAINTER_LIST_SEGMENT_MASK = ( 1 << PAINTER_LIST_ENTRY_SHIFT ) - 1;

// A brick to paint. Mirrors Tr2PainterLayout::SplatJob field for field: a field added there goes in the same place here.
struct SplatJob
{
    // The object-space position of the brick's first texel, and the texel size
    float3 origin;
    float texelSize;
    // Where its stain slot starts in PainterData; PAINTER_NO_SLOT for padding
    uint stainStart;
    // Palette entries whose texels are emptied first, bit n for entry n: all of them when the slot was just taken and
    // holds an old brick's texels
    uint clearEntries;
    // Where its segment list starts in SplatLists
    uint listStart;
};

// A segment, in its painter's object units. Mirrors Tr2PainterLayout::SplatSegment field for field: a field added there
// goes in the same place here.
struct SplatSegment
{
    float3 p0;
    float radius;
    float3 p1;
};

// The Splat pass's input, which Tr2PainterPool::Splat fills each frame:
// - SplatJobs, one per brick.
// - SplatLists, a segment list per job: a count, then a word per segment, in the order they were painted: its index in
//   SplatSegments in bits 0-27, and the palette entry it leaves in the texels it reaches in bits 28-31.
// - SplatSegments.
StructuredBuffer<SplatJob> SplatJobs;
StructuredBuffer<uint> SplatLists;
StructuredBuffer<SplatSegment> SplatSegments;

// A palette entry's type: the slot's palette is uploaded before Splat runs
uint PaletteType( uint stainStart, uint entry )
{
    return PainterPaletteEntryType( PainterPaletteEntry( stainStart, entry ) );
}

// One thread per x-row of a job's brick: a word of 8 texel indices and a word of their 8 distances. Texels whose palette
// entry was reassigned are emptied first. Then each segment, in the order painted, leaves its palette entry and its
// distance (in texels, negative inside) in the texels it covers, and in the texels within a texel outside it that no
// stain covers and no nearer edge reaches. Where the texel's stain has the segment's type, it keeps the nearer of the
// two distances, so overlapping strokes of a type join into one edge. Splat writes only the texels: the CPU uploads the
// palette, and empties entries that expire.
[numthreads( 1, 8, 8 )]
void Splat( uint3 group : SV_GroupID, uint3 groupThread : SV_GroupThreadID )
{
    SplatJob job = SplatJobs[group.x + group.y * PAINTER_MAX_DISPATCH_GROUPS];
    if( job.stainStart == PAINTER_NO_SLOT )
    {
        // Padding
        return;
    }
    uint count = SplatLists[job.listStart];
    uint row = groupThread.y + PAINTER_BRICK_TEXELS * groupThread.z;
    uint indexWord = job.stainStart + PAINTER_STAIN_INDICES + row;
    uint distanceWord = job.stainStart + PAINTER_STAIN_DISTANCES + row;

    // A slot just taken starts from no stain, as its texels hold whatever the last brick left
    uint indices = 0;
    uint distances = 0;
    if( job.clearEntries != PAINTER_STAIN_ALL_ENTRIES )
    {
        indices = PainterData[indexWord];
        distances = PainterData[distanceWord];
        [unroll]
        for( uint x = 0; x < PAINTER_BRICK_TEXELS; ++x )
        {
            uint shift = PAINTER_STAIN_INDEX_BITS * x;
            if( ( ( job.clearEntries >> ( ( indices >> shift ) & PAINTER_STAIN_INDEX_MASK ) ) & 1 ) != 0 )
            {
                indices &= ~( PAINTER_STAIN_INDEX_MASK << shift );
            }
        }
    }
    for( uint i = 0; i < count; ++i )
    {
        uint listWord = SplatLists[job.listStart + 1 + i];
        uint entry = listWord >> PAINTER_LIST_ENTRY_SHIFT;
        uint segmentType = PaletteType( job.stainStart, entry );
        SplatSegment segment = SplatSegments[listWord & PAINTER_LIST_SEGMENT_MASK];
        [unroll]
        for( uint x = 0; x < PAINTER_BRICK_TEXELS; ++x )
        {
            float3 position = job.origin + float3( x, groupThread.y, groupThread.z ) * job.texelSize;
            float distance = ( PainterSegmentDistance( position, segment.p0, segment.p1 ) - segment.radius ) / job.texelSize;
            uint shift = PAINTER_STAIN_INDEX_BITS * x;
            uint index = ( indices >> shift ) & PAINTER_STAIN_INDEX_MASK;
            // An empty texel is as far outside as a distance goes
            float old = index != 0 ? PainterStainDistance( distances >> shift ) : 1.0;
            if( distance <= 0.0 || distance < old )
            {
                if( index != 0 && PaletteType( job.stainStart, index ) == segmentType )
                {
                    distance = min( distance, old );
                }
                uint code = uint( round( clamp( distance, -1.0, 1.0 ) * PAINTER_STAIN_DISTANCE_STEPS + PAINTER_STAIN_DISTANCE_STEPS ) );
                indices = ( indices & ~( PAINTER_STAIN_INDEX_MASK << shift ) ) | ( entry << shift );
                distances = ( distances & ~( PAINTER_STAIN_INDEX_MASK << shift ) ) | ( code << shift );
            }
        }
    }
    PainterData[indexWord] = indices;
    PainterData[distanceWord] = distances;
}

technique Splat
{
    pass p0
    {
        ComputeShader = compile cs_5_0 Splat();
    }
}
