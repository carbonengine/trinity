// Copyright © 2026 CCP ehf.

// The Splat pass of the painter (Tr2PainterPool): paints the stain of the frame's strokes into the bricks they
// reach. The buffer layout is in Painter.fxh.

RWStructuredBuffer<uint> PainterData;
#define PAINTER_WRITABLE
#include "../../../include/Carbon/SpaceScene/Painter.fxh"

// The Splat pass's input, which Tr2PainterPool::Splat fills each frame:
// - Jobs, one per brick, 7 words each: the object-space position of its first texel (3 floats), the texel size (float),
//   where its stain slot starts in PainterData (0xffffffff for padding), the palette entries whose texels are
//   emptied first (bit n for entry n; all of them when the slot was just taken and holds an old brick's texels), and
//   where its segment list starts.
// - Segment lists: a count, then a word per segment, in the order they were painted: where the segment starts in bits
//   0-27, and the palette entry it leaves in the texels it reaches in bits 28-31.
// - Segments, 7 words each, in the painter's object units: p0 (3 floats), radius, p1 (3 floats).
StructuredBuffer<uint> PainterInput;

static const uint PAINTER_JOB_WORDS = 7;
static const uint PAINTER_NO_SLOT = 0xffffffff;
static const uint PAINTER_MAX_DISPATCH_GROUPS = 65535;
static const uint PAINTER_STAIN_ALL_ENTRIES = 0xffff;
static const uint PAINTER_LIST_ENTRY_SHIFT = 28;
static const uint PAINTER_LIST_OFFSET_MASK = 0x0fffffff;

float3 InputFloat3( uint word )
{
    return asfloat( uint3( PainterInput[word], PainterInput[word + 1], PainterInput[word + 2] ) );
}

// A palette entry's type: the slot's palette is uploaded before Splat runs
uint PaletteType( uint stainStart, uint entry )
{
    return ( PainterData[stainStart + entry / 2] >> ( 16 * ( entry & 1 ) ) ) & 0xff;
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
    uint job = ( group.x + group.y * PAINTER_MAX_DISPATCH_GROUPS ) * PAINTER_JOB_WORDS;
    uint stainStart = PainterInput[job + 4];
    if( stainStart == PAINTER_NO_SLOT )
    {
        // Padding
        return;
    }
    uint clearMask = PainterInput[job + 5];
    uint list = PainterInput[job + 6];
    uint count = PainterInput[list];
    float3 origin = InputFloat3( job );
    float texelSize = asfloat( PainterInput[job + 3] );
    uint indexWord = stainStart + PAINTER_STAIN_PALETTE_WORDS + groupThread.y + PAINTER_BRICK_TEXELS * groupThread.z;
    uint distanceWord = indexWord + PAINTER_STAIN_INDEX_WORDS;

    // A slot just taken starts from no stain, as its texels hold whatever the last brick left
    uint indices = 0;
    uint distances = 0;
    if( clearMask != PAINTER_STAIN_ALL_ENTRIES )
    {
        indices = PainterData[indexWord];
        distances = PainterData[distanceWord];
        [unroll]
        for( uint x = 0; x < PAINTER_BRICK_TEXELS; ++x )
        {
            uint shift = PAINTER_STAIN_INDEX_BITS * x;
            if( ( ( clearMask >> ( ( indices >> shift ) & PAINTER_STAIN_INDEX_MASK ) ) & 1 ) != 0 )
            {
                indices &= ~( PAINTER_STAIN_INDEX_MASK << shift );
            }
        }
    }
    for( uint i = 0; i < count; ++i )
    {
        uint segment = PainterInput[list + 1 + i];
        uint start = segment & PAINTER_LIST_OFFSET_MASK;
        uint entry = segment >> PAINTER_LIST_ENTRY_SHIFT;
        uint segmentType = PaletteType( stainStart, entry );
        float3 p0 = InputFloat3( start );
        float radius = asfloat( PainterInput[start + 3] );
        float3 p1 = InputFloat3( start + 4 );
        [unroll]
        for( uint x = 0; x < PAINTER_BRICK_TEXELS; ++x )
        {
            float3 position = origin + float3( x, groupThread.y, groupThread.z ) * texelSize;
            float distance = ( PainterSegmentDistance( position, p0, p1 ) - radius ) / texelSize;
            uint shift = PAINTER_STAIN_INDEX_BITS * x;
            uint index = ( indices >> shift ) & PAINTER_STAIN_INDEX_MASK;
            // An empty texel is as far outside as a distance goes
            float old = index != 0 ? PainterStainDistance( distances >> shift ) : 1.0;
            if( distance <= 0.0 || distance < old )
            {
                if( index != 0 && PaletteType( stainStart, index ) == segmentType )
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
