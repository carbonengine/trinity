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
// - Unit u at unitBase + 66 u (PAINTER_UNIT_WORDS) holds a node or a brick's stain slot.
// - A node's unit starts with its 4^3 entries. Below the top-level table come depth levels of nodes (at most 8), each
//   covering 4 of the level below along each axis; an entry is the unit of the node a level below + 1. Level 0 nodes
//   are pages, whose entries are the unit of a brick's stain slot + 1, for 4^3 bricks. 0 = none.
// - A stain slot (PAINTER_STAIN_ below) is a palette, then a word per x-row of texels.
//   - The palette: 4 entries of 16 bits, two to a word (the lower first). An entry is a type in bits 0-7 (0 = none)
//     and the step of the stain clock it expires at in bits 8-15 (PainterPaletteEntry). Entry 0 is never used: index 0
//     means no stain. The CPU uploads it.
//   - Word y + 8z of the rows holds the x-row of 8 texels, texel x in bits 4x to 4x + 3: a 2-bit index into the palette
//     in bits 4x and 4x + 1, and a 2-bit distance in bits 4x + 2 and 4x + 3. The distance is d texels to the edge of the
//     stain the index points at, negative inside and clamped to [-1, 1], as round( 1.5 d ) + 1.5, so -1, -1/3, 1/3 or
//     1. Texels just outside a stroke hold its entry and a distance over 0, so the sampler can interpolate the
//     distances and put the edge between texels. The Splat pass writes them; an empty texel's distance means nothing.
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

// A texel takes 4 bits of its row's word: its palette index in the lower 2, its distance in the upper 2
static const uint PAINTER_STAIN_TEXEL_BITS = 4;
static const uint PAINTER_STAIN_TEXEL_MASK = ( 1 << PAINTER_STAIN_TEXEL_BITS ) - 1;
static const uint PAINTER_STAIN_INDEX_BITS = 2;
static const uint PAINTER_STAIN_INDEX_MASK = ( 1 << PAINTER_STAIN_INDEX_BITS ) - 1;
static const uint PAINTER_STAIN_DISTANCE_SHIFT = PAINTER_STAIN_INDEX_BITS;
static const uint PAINTER_STAIN_DISTANCE_MASK = 3;
// Distances are kept in [-1, 1] texels, in 4 levels 2/3 apart
static const float PAINTER_STAIN_DISTANCE_STEPS = 1.5;
// A stain slot, field by field as Tr2PainterLayout::StainSlot: where each field starts in it, then the size of a unit,
// which holds a stain slot or a node
static const uint PAINTER_STAIN_PALETTE = 0;
static const uint PAINTER_STAIN_ROWS = PAINTER_STAIN_PALETTE + 2;
static const uint PAINTER_UNIT_WORDS = PAINTER_STAIN_ROWS + PAINTER_BRICK_TEXELS * PAINTER_BRICK_TEXELS;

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

// A texel's distance to its stain's edge, from its 2 bits (the lowest of code)
float PainterStainDistance( uint code )
{
    return float( code & PAINTER_STAIN_DISTANCE_MASK ) / PAINTER_STAIN_DISTANCE_STEPS - 1.0;
}

float4 _PainterUnpackHalf4( uint rg, uint ba )
{
    return float4( f16tof32( rg ), f16tof32( rg >> 16 ), f16tof32( ba ), f16tof32( ba >> 16 ) );
}

// The pool's header, at word 0. Mirrors Tr2PainterLayout::PoolHeader field for field: a field added there goes in the
// same place here and in PainterLoadPoolHeader.
struct PainterPoolHeader
{
    // First word of the unit region, which holds the nodes and the stain slots
    uint unitBase;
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

// Read the word (or 3 words) at `word` and advance `word` past them, so the loaders below read a record's fields in order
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
    header.unitBase = _PainterRead( word );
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

// Reads entry `index` of the palette of the stain slot at stainStart. An entry holds a stain type in bits 0-7 (0 = none)
// and the step of the stain clock it expires at in bits 8-15. Entries go two to a word, the lower first.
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

void _PainterSampleImpacts( PainterHeader header, float3 posGrid, inout PainterSample result )
{
    if( header.impactCount == 0 )
    {
        return;
    }
    // The impacts listed for the cell the position is in, from the cell grid after the impacts: reading the cells per
    // unit moves gridWord to the list starts
    uint gridWord = header.impactStart + header.impactCount * PAINTER_IMPACT_WORDS;
    float3 cellsPerUnit = _PainterReadFloat3( gridWord );
    uint3 cell = uint3( clamp( floor( ( posGrid - header.origin ) * cellsPerUnit ), 0.0, float( PAINTER_IMPACT_CELLS_SIDE - 1 ) ) );
    uint startWord = gridWord + cell.x + PAINTER_IMPACT_CELLS_SIDE * ( cell.y + PAINTER_IMPACT_CELLS_SIDE * cell.z );
    uint listStart = PainterData[startWord];
    uint listEnd = PainterData[startWord + 1];
    uint listWord = gridWord + PAINTER_IMPACT_CELLS + 1;
    for( uint n = listStart; n < listEnd; ++n )
    {
        uint impactNumber = PainterData[listWord + n];
        PainterImpact impact = PainterLoadImpact( header.impactStart + impactNumber * PAINTER_IMPACT_WORDS );
        float distance = PainterSegmentDistance( posGrid, impact.p0, impact.p1 );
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

// Finds the stain slot of a brick by walking the painter's tree from its top-level table down to the brick's page.
// Returns the slot's first word, or 0 when the brick is outside the table or has no slot (a slot never starts at 0, as
// the pool's header is there).
uint _PainterFindStainSlot( uint headerIndex, PainterHeader header, float3 brickF )
{
    uint3 topDimensions = header.topDimensions;
    uint3 brick = uint3( max( brickF, 0.0 ) );
    uint3 top = brick >> ( PAINTER_NODE_SIDE_BITS * header.depth );
    if( any( brickF < 0.0 ) || any( top >= topDimensions ) )
    {
        return 0;
    }
    uint entry = PainterData[headerIndex + PAINTER_HEADER_WORDS + top.x + topDimensions.x * ( top.y + topDimensions.y * top.z )];
    // Each entry is a unit + 1 (0 = none): a node a level down, and in the page at level 0, the brick's stain slot
    PainterPoolHeader pool = PainterLoadPoolHeader();
    [loop]
    for( uint level = header.depth; level > 0 && entry != 0; --level )
    {
        uint3 index = ( brick >> ( PAINTER_NODE_SIDE_BITS * ( level - 1 ) ) ) & ( PAINTER_NODE_SIDE - 1 );
        entry = PainterData[pool.unitBase + ( entry - 1 ) * PAINTER_UNIT_WORDS + index.x + PAINTER_NODE_SIDE * ( index.y + PAINTER_NODE_SIDE * index.z )];
    }
    if( entry == 0 )
    {
        return 0;
    }
    return pool.unitBase + ( entry - 1 ) * PAINTER_UNIT_WORDS;
}

void _PainterSampleStain( uint headerIndex, PainterHeader header, float3 posGrid, inout PainterSample result )
{
    float3 texels = ( posGrid - header.origin ) * header.texelsPerUnit;
    float3 brickF = floor( texels / float( PAINTER_BRICK_SPAN ) );
    uint stainStart = _PainterFindStainSlot( headerIndex, header, brickF );
    if( stainStart == 0 )
    {
        return;
    }
    PainterPoolHeader pool = PainterLoadPoolHeader();

    // The 8 texels around the position, all in the brick thanks to the shared faces, each with its trilinear weight
    float fadeSteps = pool.stainFadeSteps;
    float3 local = texels - float( PAINTER_BRICK_SPAN ) * brickF;
    uint3 base = min( uint3( local ), PAINTER_BRICK_SPAN - 1 );
    float3 fraction = local - float3( base );
    // The x-rows they are in: (y, z), (y + 1, z), (y, z + 1) and (y + 1, z + 1)
    uint row = base.y + PAINTER_BRICK_TEXELS * base.z;
    uint rowStart = stainStart + PAINTER_STAIN_ROWS + row;
    uint rows[4];
    rows[0] = PainterData[rowStart];
    rows[1] = PainterData[rowStart + 1];
    rows[2] = PainterData[rowStart + PAINTER_BRICK_TEXELS];
    rows[3] = PainterData[rowStart + PAINTER_BRICK_TEXELS + 1];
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
        uint texel = rows[corner >> 1] >> ( PAINTER_STAIN_TEXEL_BITS * ( base.x + offset.x ) );
        uint index = texel & PAINTER_STAIN_INDEX_MASK;
        uint stain = index != 0 ? PainterPaletteEntry( stainStart, index ) : 0;
        float left = PainterStainStepsLeft( stain );
        types[corner] = left > 0.0 ? PainterPaletteEntryType( stain ) : 0;
        distances[corner] = PainterStainDistance( texel >> PAINTER_STAIN_DISTANCE_SHIFT );
        weights[corner] = axisWeights.x * axisWeights.y * axisWeights.z;
        fades[corner] = fadeSteps > 0.0 ? saturate( left / fadeSteps ) : 1.0;
    }
    // Pick the type the position is deepest in. For each corner's type, interpolate the distance over all 8 corners,
    // counting corners of other types and empty ones as fully outside (1). Its fade is the weighted average over the
    // corners of that type.
    [unroll]
    for( uint candidate = 0; candidate < 8; ++candidate )
    {
        float distance = 0.0;
        float fade = 0.0;
        float weight = 0.0;
        [unroll]
        for( uint other = 0; other < 8; ++other )
        {
            bool sameType = types[other] == types[candidate];
            distance += weights[other] * ( sameType ? distances[other] : 1.0 );
            fade += sameType ? weights[other] * fades[other] : 0.0;
            weight += sameType ? weights[other] : 0.0;
        }
        if( types[candidate] != 0 && distance < result.stainDistance )
        {
            result.stainType = types[candidate];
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
