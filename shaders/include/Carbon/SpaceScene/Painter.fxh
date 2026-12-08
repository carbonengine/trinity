// Copyright © 2026 CCP ehf.

#ifndef CARBON_SPACESCENE_PAINTER_FXH
#define CARBON_SPACESCENE_PAINTER_FXH

// Samples the paint a Tr2Painter holds for the object being drawn.
// Set a Tr2Painter as the object's painter, which puts its index in PerObjectPS.PainterIndex, then call
// PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ). Nothing needs binding:
// PainterData is registered by the engine.
//
// Paint comes in two kinds, and the material decides what both look like:
// - Impacts: segments painted lately, drawn exactly from the frame's list until they end. Each is a colour, already
//   evaluated for this frame, or a damage type (its brush's brushType) with its age.
// - Stain: a type per texel that stays until it expires, fading out before then, with the texel's distance to the
//   stain's edge so the edge is smooth between texels.
//
// Layout of PainterData, in words, as Tr2PainterLayout in trinity/Painter/Tr2PainterPool.h has it. Its records are the
// structs below, field for field, which loaders read in order:
// - At word 0: the pool's header (PainterPoolHeader).
// - At the painter index: the mesh's entry (PainterMeshEntry): from the mesh's space to the painter's grid, and where
//   the painter's header is. Each paintable mesh of an object has its own, all on the object's one painter.
// - At the header index: the painter's header (PainterHeader), then its top-level table: one entry per 4^depth bricks
//   along each axis, node + 1 (0 = nothing there).
// - Bricks of 8^3 texels share faces with their neighbours, so brick b covers texels 7b to 7b + 7 along each axis.
// - Node n at nodeBase + 64 n: 4^3 entries (256 B). Below the top-level table come depth levels of nodes (at most 7),
//   each covering 4 of the level below along each axis; an entry is the node a level below + 1. Level 0 nodes are
//   pages, whose entries are a brick's stain slot + 1, for 4^3 bricks. 0 = none.
// - Stain slot s at stainBase + 136 s (PAINTER_STAIN_ below): a palette, then a 4-bit index into it per texel, then a
//   4-bit distance per texel to its stain's edge.
//   - The palette: 16 entries of 16 bits, two to a word (the lower first). An entry is a type in bits 0-7 (0 = none)
//     and the step of the stain clock it expires at in bits 8-15 (PainterPaletteEntry). Entry 0 is never used: index 0
//     means no stain. The CPU uploads it.
//   - The texels' indices: word y + 8z of them holds the x-row of 8 texels, x in bits 4x to 4x + 3. The Splat pass
//     writes them.
//   - The texels' distances, laid out as the indices: d texels to the edge of the stain the index points at, negative
//     inside and clamped to [-1, 1], as round( 7 d ) + 7. Texels just outside a stroke hold its entry and a distance
//     over 0, so the sampler can interpolate the distances and put the edge between texels. The Splat pass writes
//     them; an empty texel's distance means nothing.
// - The frame's impacts (PainterImpact), in their painters' object units, each painter's followed by their cell grid.
// - Texels in a brick and entries in a node go x fastest, then y, then z.

#ifndef PAINTER_WRITABLE
StructuredBuffer<uint> PainterData <bool AutoRegister = true;>;
#endif

// Bricks, and the nodes of the tree
static const uint PAINTER_BRICK_TEXELS = 8;
static const uint PAINTER_BRICK_SPAN = PAINTER_BRICK_TEXELS - 1;
static const uint PAINTER_NODE_SIDE_BITS = 2;
static const uint PAINTER_NODE_SIDE = 1 << PAINTER_NODE_SIDE_BITS;
static const uint PAINTER_NODE_WORDS = PAINTER_NODE_SIDE * PAINTER_NODE_SIDE * PAINTER_NODE_SIDE;

// A texel's palette index and its distance take 4 bits each
static const uint PAINTER_STAIN_INDEX_BITS = 4;
static const uint PAINTER_STAIN_INDEX_MASK = ( 1 << PAINTER_STAIN_INDEX_BITS ) - 1;
// Distances are kept in [-1, 1] texels, in steps of 1/7
static const float PAINTER_STAIN_DISTANCE_STEPS = 7.0;
// A stain slot, field by field as Tr2PainterLayout::StainSlot: where each field starts in it, then the slot's size
static const uint PAINTER_STAIN_PALETTE = 0;
static const uint PAINTER_STAIN_INDICES = PAINTER_STAIN_PALETTE + 8;
static const uint PAINTER_STAIN_DISTANCES = PAINTER_STAIN_INDICES + PAINTER_BRICK_TEXELS * PAINTER_BRICK_TEXELS;
static const uint PAINTER_STAIN_SLOT_WORDS = PAINTER_STAIN_DISTANCES + PAINTER_BRICK_TEXELS * PAINTER_BRICK_TEXELS;

// The words of PainterHeader (where the top-level table starts), of PainterMeshEntry and of PainterImpact
static const uint PAINTER_HEADER_WORDS = 10;
static const uint PAINTER_MESH_ENTRY_WORDS = 13;
static const uint PAINTER_IMPACT_WORDS = 12;
// A painter's impacts are followed by their cell grid, as Tr2PainterLayout::ImpactGrid has it: 3 floats of cells per
// unit, the start of each cell's list in the index list and then its length, then the index list
static const uint PAINTER_IMPACT_CELLS_SIDE = 8;
static const uint PAINTER_IMPACT_CELLS = PAINTER_IMPACT_CELLS_SIDE * PAINTER_IMPACT_CELLS_SIDE * PAINTER_IMPACT_CELLS_SIDE;

struct PainterSample
{
    // The colour impacts reaching the position, added up, each weighted by (1 - d / radius)^falloff. Add .rgb to
    // emission.
    float4 impactColour;
    // The typed impact reaching the position most strongly: its brush's brushType (0 = none), its age as a fraction of
    // its time, and its weight
    uint brushType;
    float impactAge;
    float impactWeight;
    // The stain type the position is deepest in (0 = none); the position's distance to that stain's edge in texels,
    // negative inside and in [-1, 1] (1 where there is none); and how much of the stain is left as it fades out, 0 to 1.
    // The distance is smooth across texels: take the stain where it is under 0, anti-aliased with its fwidth.
    uint stainType;
    float stainDistance;
    float stainFade;
};

// A texel's distance to its stain's edge, from its 4 bits (the lowest of code)
float PainterStainDistance( uint code )
{
    return float( code & PAINTER_STAIN_INDEX_MASK ) / PAINTER_STAIN_DISTANCE_STEPS - 1.0;
}

float4 _PainterUnpackHalf4( uint rg, uint ba )
{
    return float4( f16tof32( rg ), f16tof32( rg >> 16 ), f16tof32( ba ), f16tof32( ba >> 16 ) );
}

// The pool's header, at word 0. Mirrors Tr2PainterLayout::PoolHeader field for field: a field added there goes in the
// same place here and in PainterLoadPoolHeader.
struct PainterPoolHeader
{
    // First word of the node region and of the stain region
    uint nodeBase;
    uint stainBase;
    // Now on the stain clock: steps since its origin, modulo 256
    float stainClock;
    // Steps a stain fades out over before it expires; 0 for no fade
    float stainFadeSteps;
};

// A mesh's entry, at the painter index. Mirrors Tr2PainterLayout::PainterMeshEntry field for field: a field added there
// goes in the same place here and in PainterLoadMeshEntry, and into PAINTER_MESH_ENTRY_WORDS.
struct PainterMeshEntry
{
    // The rows of a row-vector transform from the mesh's space to the grid's, translation last
    float3 toGrid[4];
    // Where the painter's header starts; 0 while there is nothing to sample
    uint header;
};

// A painter's header, at the header index. Mirrors Tr2PainterLayout::PainterHeader field for field: a field added there
// goes in the same place here and in PainterLoadHeader, and into PAINTER_HEADER_WORDS.
struct PainterHeader
{
    // The grid's origin, in object units
    float3 origin;
    // 1 / texel size: texels per object unit
    float texelsPerUnit;
    // The top-level table's dimensions
    uint3 topDimensions;
    // Levels of nodes below the top-level table, the pages included
    uint depth;
    // Where the painter's impacts start, and how many there are
    uint impactStart;
    uint impactCount;
};

// An impact of the frame's list, in its painter's object units. Mirrors Tr2PainterLayout::DrawnImpact field for field: a
// field added there goes in the same place here and in PainterLoadImpact, and into PAINTER_IMPACT_WORDS.
struct PainterImpact
{
    float3 p0;
    float radius;
    float3 p1;
    // The weight at a distance d is (1 - d / radius)^falloff
    float falloff;
    // Its brush's brushType: 0 for a colour
    uint brushType;
    // As a fraction of its time
    float age;
    // RGBA16F, for a colour
    uint2 colour;
};

// The word at word, or the 3 from it, moving word past them: the loaders read a record's fields in order
uint _PainterRead( inout uint word )
{
    uint value = PainterData[word];
    word += 1;
    return value;
}

uint3 _PainterRead3( inout uint word )
{
    uint3 value = uint3( PainterData[word], PainterData[word + 1], PainterData[word + 2] );
    word += 3;
    return value;
}

// The 3 words from word as floats, moving word past them. Through a local: Frontier's shader compiler takes
// asfloat( _PainterRead3( word ) ) for a float2.
float3 _PainterReadFloat3( inout uint word )
{
    uint3 bits = _PainterRead3( word );
    return asfloat( bits );
}

PainterPoolHeader PainterLoadPoolHeader()
{
    uint word = 0;
    PainterPoolHeader header;
    header.nodeBase = _PainterRead( word );
    header.stainBase = _PainterRead( word );
    header.stainClock = asfloat( _PainterRead( word ) );
    header.stainFadeSteps = asfloat( _PainterRead( word ) );
    return header;
}

PainterMeshEntry PainterLoadMeshEntry( uint painterIndex )
{
    uint word = painterIndex;
    PainterMeshEntry entry;
    [unroll]
    for( uint i = 0; i < 4; ++i )
    {
        entry.toGrid[i] = _PainterReadFloat3( word );
    }
    entry.header = _PainterRead( word );
    return entry;
}

PainterHeader PainterLoadHeader( uint headerIndex )
{
    uint word = headerIndex;
    PainterHeader header;
    header.origin = _PainterReadFloat3( word );
    header.texelsPerUnit = asfloat( _PainterRead( word ) );
    header.topDimensions = _PainterRead3( word );
    header.depth = _PainterRead( word );
    header.impactStart = _PainterRead( word );
    header.impactCount = _PainterRead( word );
    return header;
}

PainterImpact PainterLoadImpact( uint word )
{
    PainterImpact impact;
    impact.p0 = _PainterReadFloat3( word );
    impact.radius = asfloat( _PainterRead( word ) );
    impact.p1 = _PainterReadFloat3( word );
    impact.falloff = asfloat( _PainterRead( word ) );
    impact.brushType = _PainterRead( word );
    impact.age = asfloat( _PainterRead( word ) );
    impact.colour.x = _PainterRead( word );
    impact.colour.y = _PainterRead( word );
    return impact;
}

// Entry index of the palette of the stain slot at stainStart: a stain type in bits 0-7 (0 = none), and the step of the
// stain clock it expires at in bits 8-15. Entries go two to a word, the lower first.
uint PainterPaletteEntry( uint stainStart, uint index )
{
    return ( PainterData[stainStart + PAINTER_STAIN_PALETTE + index / 2] >> ( 16 * ( index & 1 ) ) ) & 0xffff;
}

uint PainterPaletteEntryType( uint entry )
{
    return entry & 0xff;
}

uint PainterPaletteEntryStep( uint entry )
{
    return entry >> 8;
}

// Distance from a point to a segment, measured from the segment's start as Tr2Painter does
float PainterSegmentDistance( float3 position, float3 p0, float3 p1 )
{
    float3 v = position - p0;
    float3 direction = p1 - p0;
    float length2 = dot( direction, direction );
    float t = length2 > 1e-18 ? saturate( dot( v, direction ) / length2 ) : 0.0;
    return length( v - direction * t );
}

// Steps of the stain clock until a stain palette entry expires: above 0 while it shows. The clock wraps every 256 steps
// and a stain lasts at most 120, so the difference is taken within -128 to 128.
float PainterStainStepsLeft( uint stain )
{
    PainterPoolHeader pool = PainterLoadPoolHeader();
    float left = float( PainterPaletteEntryStep( stain ) ) - pool.stainClock;
    if( left <= -128.0 )
    {
        left += 256.0;
    }
    else if( left > 128.0 )
    {
        left -= 256.0;
    }
    return left;
}

void _PainterSampleImpacts( PainterHeader header, float3 posObj, inout PainterSample result )
{
    if( header.impactCount == 0 )
    {
        return;
    }
    // The impacts listed for the cell the position is in, from the cell grid after the impacts: reading the cells per
    // unit moves gridWord to the list starts
    uint gridWord = header.impactStart + header.impactCount * PAINTER_IMPACT_WORDS;
    float3 cellsPerUnit = _PainterReadFloat3( gridWord );
    uint3 cell = uint3( clamp( floor( ( posObj - header.origin ) * cellsPerUnit ), 0.0, float( PAINTER_IMPACT_CELLS_SIDE - 1 ) ) );
    uint startWord = gridWord + cell.x + PAINTER_IMPACT_CELLS_SIDE * ( cell.y + PAINTER_IMPACT_CELLS_SIDE * cell.z );
    uint first = PainterData[startWord];
    uint end = PainterData[startWord + 1];
    uint listWord = gridWord + PAINTER_IMPACT_CELLS + 1;
    for( uint n = first; n < end; ++n )
    {
        uint i = PainterData[listWord + n];
        PainterImpact impact = PainterLoadImpact( header.impactStart + i * PAINTER_IMPACT_WORDS );
        float distance = PainterSegmentDistance( posObj, impact.p0, impact.p1 );
        if( distance < impact.radius )
        {
            // pow( 0, 0 ) is NaN on the GPU: a falloff of 0 is a flat weight of 1
            float weight = impact.falloff > 0.0 ? pow( saturate( 1.0 - distance / impact.radius ), impact.falloff ) : 1.0;
            if( impact.brushType == 0 )
            {
                result.impactColour += weight * _PainterUnpackHalf4( impact.colour.x, impact.colour.y );
            }
            else if( weight > result.impactWeight )
            {
                result.brushType = impact.brushType;
                result.impactAge = impact.age;
                result.impactWeight = weight;
            }
        }
    }
}

void _PainterSampleStain( uint headerIndex, PainterHeader header, float3 posObj, inout PainterSample result )
{
    // The brick the position is in, and its top-level entry
    float3 texels = ( posObj - header.origin ) * header.texelsPerUnit;
    float3 brickF = floor( texels / float( PAINTER_BRICK_SPAN ) );
    uint3 topDimensions = header.topDimensions;
    uint3 brick = uint3( max( brickF, 0.0 ) );
    uint3 top = brick >> ( PAINTER_NODE_SIDE_BITS * header.depth );
    if( any( brickF < 0.0 ) || any( top >= topDimensions ) )
    {
        return;
    }
    uint entry = PainterData[headerIndex + PAINTER_HEADER_WORDS + top.x + topDimensions.x * ( top.y + topDimensions.y * top.z )];
    // Down the nodes to the brick's page, whose entry is the brick's stain slot + 1
    PainterPoolHeader pool = PainterLoadPoolHeader();
    [loop]
    for( uint level = header.depth; level > 0 && entry != 0; --level )
    {
        uint3 index = ( brick >> ( PAINTER_NODE_SIDE_BITS * ( level - 1 ) ) ) & ( PAINTER_NODE_SIDE - 1 );
        entry = PainterData[pool.nodeBase + ( entry - 1 ) * PAINTER_NODE_WORDS + index.x + PAINTER_NODE_SIDE * ( index.y + PAINTER_NODE_SIDE * index.z )];
    }
    if( entry == 0 )
    {
        return;
    }
    uint stainStart = pool.stainBase + ( entry - 1 ) * PAINTER_STAIN_SLOT_WORDS;

    // The 8 texels around the position, all in the brick thanks to the shared faces, each with its trilinear weight
    float fadeSteps = pool.stainFadeSteps;
    float3 local = texels - float( PAINTER_BRICK_SPAN ) * brickF;
    uint3 base = min( uint3( local ), PAINTER_BRICK_SPAN - 1 );
    float3 fraction = local - float3( base );
    // The x-rows of indices and of distances they are in: (y, z), (y + 1, z), (y, z + 1) and (y + 1, z + 1)
    uint row = base.y + PAINTER_BRICK_TEXELS * base.z;
    uint rowStart = stainStart + PAINTER_STAIN_INDICES + row;
    uint rows[4];
    rows[0] = PainterData[rowStart];
    rows[1] = PainterData[rowStart + 1];
    rows[2] = PainterData[rowStart + PAINTER_BRICK_TEXELS];
    rows[3] = PainterData[rowStart + PAINTER_BRICK_TEXELS + 1];
    uint distanceStart = stainStart + PAINTER_STAIN_DISTANCES + row;
    uint distanceRows[4];
    distanceRows[0] = PainterData[distanceStart];
    distanceRows[1] = PainterData[distanceStart + 1];
    distanceRows[2] = PainterData[distanceStart + PAINTER_BRICK_TEXELS];
    distanceRows[3] = PainterData[distanceStart + PAINTER_BRICK_TEXELS + 1];
    uint types[8];
    float distances[8];
    float weights[8];
    float fades[8];
    [unroll]
    for( uint corner = 0; corner < 8; ++corner )
    {
        uint3 offset = uint3( corner & 1, ( corner >> 1 ) & 1, corner >> 2 );
        float3 axisWeights = lerp( 1.0 - fraction, fraction, float3( offset ) );
        // Its palette index, and the palette entry it points at: none for index 0
        uint shift = PAINTER_STAIN_INDEX_BITS * ( base.x + offset.x );
        uint index = ( rows[corner >> 1] >> shift ) & PAINTER_STAIN_INDEX_MASK;
        uint stain = index != 0 ? PainterPaletteEntry( stainStart, index ) : 0;
        float left = PainterStainStepsLeft( stain );
        types[corner] = left > 0.0 ? PainterPaletteEntryType( stain ) : 0;
        distances[corner] = PainterStainDistance( distanceRows[corner >> 1] >> shift );
        weights[corner] = axisWeights.x * axisWeights.y * axisWeights.z;
        fades[corner] = fadeSteps > 0.0 ? saturate( left / fadeSteps ) : 1.0;
    }
    // The type the position is deepest in: each type's distance interpolated, with the texels of other types and the
    // empty ones as outside (1). Its fade is its texels' average.
    [unroll]
    for( uint i = 0; i < 8; ++i )
    {
        float distance = 0.0;
        float fade = 0.0;
        float weight = 0.0;
        [unroll]
        for( uint j = 0; j < 8; ++j )
        {
            bool same = types[j] == types[i];
            distance += weights[j] * ( same ? distances[j] : 1.0 );
            fade += same ? weights[j] * fades[j] : 0.0;
            weight += same ? weights[j] : 0.0;
        }
        if( types[i] != 0 && distance < result.stainDistance )
        {
            result.stainType = types[i];
            result.stainDistance = distance;
            result.stainFade = fade / max( weight, 1e-6 );
        }
    }
}

// Samples the impacts and the stain at a position in the mesh's space, times fade: the mesh's entry takes it into the
// painter's grid. Use the undisplaced position, or paint drifts with the displacement. Returns no paint (zeros, and a
// stain distance of 1) where nothing is painted, and reads nothing more than the entry when painterIndex is 0 or fade
// is 0.
PainterSample PainterSampleVolume( uint painterIndex, float3 posObj, float fade )
{
    PainterSample result;
    result.impactColour = 0;
    result.brushType = 0;
    result.impactAge = 0;
    result.impactWeight = 0;
    result.stainType = 0;
    result.stainDistance = 1;
    result.stainFade = 0;
    if( painterIndex == 0 || fade <= 0.0 )
    {
        return result;
    }
    PainterMeshEntry entry = PainterLoadMeshEntry( painterIndex );
    if( entry.header == 0 )
    {
        return result;
    }
    float3 posGrid = posObj.x * entry.toGrid[0] + posObj.y * entry.toGrid[1] + posObj.z * entry.toGrid[2] + entry.toGrid[3];
    PainterHeader header = PainterLoadHeader( entry.header );
    _PainterSampleImpacts( header, posGrid, result );
    _PainterSampleStain( entry.header, header, posGrid, result );
    result.impactColour *= fade;
    result.impactWeight *= fade;
    result.stainFade *= fade;
    return result;
}

#endif // CARBON_SPACESCENE_PAINTER_FXH
