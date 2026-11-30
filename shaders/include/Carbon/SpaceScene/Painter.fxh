// Copyright © 2026 CCP ehf.

#ifndef CARBON_SPACESCENE_PAINTER_FXH
#define CARBON_SPACESCENE_PAINTER_FXH

// Samples the paint an EveChildPainter holds for the object being drawn.
// Add an EveChildPainter to the object's effectChildren, which puts its index in PerObjectPS.PainterIndex, then call
// PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ). Nothing needs binding:
// PainterData is registered by the engine.
//
// Paint comes in two kinds, and the material decides what both look like:
// - Impacts: segments painted lately, drawn exactly from the frame's list until they end. Each is a colour, already
//   evaluated for this frame, or a damage type (its brush's brushType) with its age.
// - Stain: a type per texel that stays until it expires, fading out before then, with the texel's distance to the
//   stain's edge so the edge is smooth between texels.
//
// Layout of PainterData, in words (must match Tr2PainterLayout in trinity/Painter/Tr2PainterPool.h):
// - Words 0-3: first word of the node and stain regions; now on the stain clock (float: steps, modulo 256); the steps a
//   stain fades out over before it expires (float, 0 = no fade).
// - At the painter index: origin in object units (3 floats), 1 / texel size in object units (float), top-level table
//   dimensions (3 uints), the tree's depth, where its impacts start and how many there are. Then the top-level table:
//   one entry per 4^depth bricks along each axis, node + 1 (0 = nothing there).
// - Bricks of 8^3 texels share faces with their neighbours, so brick b covers texels 7b to 7b + 7 along each axis.
// - Node n at nodeBase + 64 n: 4^3 entries (256 B). Below the top-level table come depth levels of nodes (at most 7),
//   each covering 4 of the level below along each axis; an entry is the node a level below + 1. Level 0 nodes are
//   pages, whose entries are a brick's stain slot + 1, for 4^3 bricks. 0 = none.
// - Stain slot s at stainBase + 136 s: a palette, then a 4-bit index into it per texel, then a 4-bit distance per
//   texel to its stain's edge.
//   - Words 0-7: the palette, 16 entries of 16 bits, two to a word (the lower first). An entry is a type in bits 0-7
//     (0 = none) and the step of the stain clock it expires at in bits 8-15. Entry 0 is never used: index 0 means no
//     stain. The CPU uploads it.
//   - Words 8-71: the texels' indices. Word 8 + y + 8z holds the x-row of 8 texels, x in bits 4x to 4x + 3. The Splat
//     pass writes them.
//   - Words 72-135: the texels' distances, laid out as the indices: d texels to the edge of the stain the index points
//     at, negative inside and clamped to [-1, 1], as round( 7 d ) + 7. Texels just outside a stroke hold its entry and
//     a distance over 0, so the sampler can interpolate the distances and put the edge between texels. The Splat pass
//     writes them; an empty texel's distance means nothing.
// - Impacts, 12 words each, in the painter's object units: p0 (3 floats), radius, p1 (3 floats), falloff, brushType
//   (0 = colour), age as a fraction of its time (float), colour as RGBA16F (two words, for brushType 0).
// - Texels in a brick and entries in a node go x fastest, then y, then z.

#ifndef PAINTER_WRITABLE
StructuredBuffer<uint> PainterData <bool AutoRegister = true;>;
#endif

static const uint PAINTER_NODE_BASE = 0;
static const uint PAINTER_STAIN_BASE = 1;
static const uint PAINTER_STAIN_CLOCK = 2;
static const uint PAINTER_STAIN_FADE_STEPS = 3;
static const uint PAINTER_DEPTH = 7;
static const uint PAINTER_IMPACT_START = 8;
static const uint PAINTER_HEADER_WORDS = 10;
static const uint PAINTER_BRICK_TEXELS = 8;
static const uint PAINTER_BRICK_SPAN = PAINTER_BRICK_TEXELS - 1;
static const uint PAINTER_NODE_SIDE_BITS = 2;
static const uint PAINTER_NODE_SIDE = 1 << PAINTER_NODE_SIDE_BITS;
static const uint PAINTER_NODE_WORDS = PAINTER_NODE_SIDE * PAINTER_NODE_SIDE * PAINTER_NODE_SIDE;
static const uint PAINTER_STAIN_INDEX_BITS = 4;
static const uint PAINTER_STAIN_INDEX_MASK = ( 1 << PAINTER_STAIN_INDEX_BITS ) - 1;
static const uint PAINTER_STAIN_PALETTE_WORDS = 8;
static const uint PAINTER_STAIN_INDEX_WORDS = 64;
static const uint PAINTER_STAIN_SLOT_WORDS = 136;
// Distances are kept in [-1, 1] texels, in steps of 1/7
static const float PAINTER_STAIN_DISTANCE_STEPS = 7.0;
static const uint PAINTER_IMPACT_WORDS = 12;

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

float3 _PainterFloat3( uint word )
{
    return asfloat( uint3( PainterData[word], PainterData[word + 1], PainterData[word + 2] ) );
}

// Distance from a point to a segment, measured from the segment's start as EveChildPainter does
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
    float left = float( stain >> 8 ) - asfloat( PainterData[PAINTER_STAIN_CLOCK] );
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

void _PainterSampleImpacts( uint painterIndex, float3 posObj, inout PainterSample result )
{
    uint start = PainterData[painterIndex + PAINTER_IMPACT_START];
    uint count = PainterData[painterIndex + PAINTER_IMPACT_START + 1];
    for( uint i = 0; i < count; ++i )
    {
        uint impact = start + i * PAINTER_IMPACT_WORDS;
        float radius = asfloat( PainterData[impact + 3] );
        float distance = PainterSegmentDistance( posObj, _PainterFloat3( impact ), _PainterFloat3( impact + 4 ) );
        if( distance < radius )
        {
            // pow( 0, 0 ) is NaN on the GPU: a falloff of 0 is a flat weight of 1
            float falloff = asfloat( PainterData[impact + 7] );
            float weight = falloff > 0.0 ? pow( saturate( 1.0 - distance / radius ), falloff ) : 1.0;
            uint type = PainterData[impact + 8];
            if( type == 0 )
            {
                result.impactColour += weight * _PainterUnpackHalf4( PainterData[impact + 10], PainterData[impact + 11] );
            }
            else if( weight > result.impactWeight )
            {
                result.brushType = type;
                result.impactAge = asfloat( PainterData[impact + 9] );
                result.impactWeight = weight;
            }
        }
    }
}

void _PainterSampleStain( uint painterIndex, float3 posObj, inout PainterSample result )
{
    // The brick the position is in, and its top-level entry
    float3 origin = _PainterFloat3( painterIndex );
    float3 texels = ( posObj - origin ) * asfloat( PainterData[painterIndex + 3] );
    float3 brickF = floor( texels / float( PAINTER_BRICK_SPAN ) );
    uint3 topDimensions = uint3( PainterData[painterIndex + 4], PainterData[painterIndex + 5], PainterData[painterIndex + 6] );
    uint depth = PainterData[painterIndex + PAINTER_DEPTH];
    uint3 brick = uint3( max( brickF, 0.0 ) );
    uint3 top = brick >> ( PAINTER_NODE_SIDE_BITS * depth );
    if( any( brickF < 0.0 ) || any( top >= topDimensions ) )
    {
        return;
    }
    uint entry = PainterData[painterIndex + PAINTER_HEADER_WORDS + top.x + topDimensions.x * ( top.y + topDimensions.y * top.z )];
    // Down the nodes to the brick's page, whose entry is the brick's stain slot + 1
    uint nodeBase = PainterData[PAINTER_NODE_BASE];
    [loop]
    for( uint level = depth; level > 0 && entry != 0; --level )
    {
        uint3 index = ( brick >> ( PAINTER_NODE_SIDE_BITS * ( level - 1 ) ) ) & ( PAINTER_NODE_SIDE - 1 );
        entry = PainterData[nodeBase + ( entry - 1 ) * PAINTER_NODE_WORDS + index.x + PAINTER_NODE_SIDE * ( index.y + PAINTER_NODE_SIDE * index.z )];
    }
    if( entry == 0 )
    {
        return;
    }
    uint stainStart = PainterData[PAINTER_STAIN_BASE] + ( entry - 1 ) * PAINTER_STAIN_SLOT_WORDS;

    // The 8 texels around the position, all in the brick thanks to the shared faces, each with its trilinear weight
    float fadeSteps = asfloat( PainterData[PAINTER_STAIN_FADE_STEPS] );
    float3 local = texels - float( PAINTER_BRICK_SPAN ) * brickF;
    uint3 base = min( uint3( local ), PAINTER_BRICK_SPAN - 1 );
    float3 fraction = local - float3( base );
    // The x-rows of indices and of distances they are in: (y, z), (y + 1, z), (y, z + 1) and (y + 1, z + 1)
    uint rowStart = stainStart + PAINTER_STAIN_PALETTE_WORDS + base.y + PAINTER_BRICK_TEXELS * base.z;
    uint rows[4];
    rows[0] = PainterData[rowStart];
    rows[1] = PainterData[rowStart + 1];
    rows[2] = PainterData[rowStart + PAINTER_BRICK_TEXELS];
    rows[3] = PainterData[rowStart + PAINTER_BRICK_TEXELS + 1];
    uint distanceStart = rowStart + PAINTER_STAIN_INDEX_WORDS;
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
        uint stain = index != 0 ? ( PainterData[stainStart + index / 2] >> ( 16 * ( index & 1 ) ) ) & 0xffff : 0;
        float left = PainterStainStepsLeft( stain );
        types[corner] = left > 0.0 ? stain & 0xff : 0;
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

// Samples the impacts and the stain at an object-space position, times fade. Use the undisplaced position, or paint
// drifts with the displacement. Returns no paint (zeros, and a stain distance of 1) where nothing is painted, and reads
// nothing when painterIndex is 0 or
// fade is 0.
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
    _PainterSampleImpacts( painterIndex, posObj, result );
    _PainterSampleStain( painterIndex, posObj, result );
    result.impactColour *= fade;
    result.impactWeight *= fade;
    result.stainFade *= fade;
    return result;
}

#endif // CARBON_SPACESCENE_PAINTER_FXH
