// Copyright © 2026 CCP ehf.

#ifndef CARBON_SPACESCENE_PAINTER_FXH
#define CARBON_SPACESCENE_PAINTER_FXH

// Samples the paint a Tr2Painter holds for the object being drawn. Give the painter to the object
// (EveSpaceObject2 or EveEffectRoot2 painter attribute), which puts its index in PerObjectPS.PainterIndex
// and its fade by size on screen in PerObjectPS.PainterFade, then call
// PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ). Nothing needs
// binding: PainterData is registered by the engine.
//
// Layout of PainterData, in words (must match Tr2PainterLayout in trinity/Painter/Tr2PainterLayout.h, whose
// constants the PAINTER_ ones below mirror):
// - Words 0-5: first word of the page, stain, alive, table, brush curve and coarse regions.
// - At the painter index: origin in object units (3 floats), 1 / texel size in object units (float),
//   top-level table dimensions (3 uints), and the painter's clock: now in ticks since its epoch (float).
// - Then the top-level table: one entry per 8^3 bricks, page index + 1 in bits 0-19 (0 = nothing
//   painted there) and coarse block + 1 in bits 20-31 (0 = none).
// - Paint lives in bricks of 8^3 texels. Neighbouring bricks share faces, so a brick spans 7 texel
//   intervals and brick b covers texels 7b to 7b + 7 along each axis.
// - Pages hold 8^3 entries, page n at pageBase + 512 n. An entry holds stain slot + 1 in bits 0-15 and
//   alive slot + 1 in bits 16-31 (0 = none).
// - Stain slot s at stainBase + 512 s, one RGBA8 word per texel (r in the low byte).
// - Alive slot s at aliveBase + 512 s, one word per texel of alive state: death time in ticks since the
//   painter's epoch (bits 8-31) and brush id (bits 0-7), 0 = nothing alive.
// - Brush b's curve at curveBase + PAINTER_BRUSH_CURVE_WORDS b, shared by every painter: samples per
//   tick (float, 0 = no glow), then PAINTER_CURVE_SAMPLES RGBA16F colours (two words each) from birth
//   to death.
// - Coarse block c at coarseBase + PAINTER_COARSE_BLOCK_WORDS c: the stain at the page's brick corners,
//   9^3 RGBA8 words; corner i of a page axis is texel 7 i of it. Where a brick has no stain slot, its
//   stain is the trilinear blend of its 8 corners.
// - Texels in a brick, entries in a page and corners in a coarse block go x fastest, then y, then z.

StructuredBuffer<uint> PainterData <bool AutoRegister = true;>;

// Texels per brick axis, and texel intervals: neighbouring bricks share faces (BRICK_TEXELS, BRICK_SPAN)
static const uint PAINTER_BRICK_TEXELS = 8;
static const uint PAINTER_BRICK_SPAN = PAINTER_BRICK_TEXELS - 1;
static const uint PAINTER_BRICK_TEXEL_COUNT = PAINTER_BRICK_TEXELS * PAINTER_BRICK_TEXELS * PAINTER_BRICK_TEXELS;
// Bricks per page axis, i.e. per top-level table entry (PAGE_BRICKS, PAGE_ENTRY_COUNT)
static const uint PAINTER_PAGE_BRICKS = 8;
static const uint PAINTER_PAGE_WORDS = PAINTER_PAGE_BRICKS * PAINTER_PAGE_BRICKS * PAINTER_PAGE_BRICKS;
// A page entry holds stain slot + 1 in its low bits and alive slot + 1 above (PAGE_ENTRY_SLOT_BITS)
static const uint PAINTER_PAGE_ENTRY_SLOT_BITS = 16;
// Bits of a top-level table entry holding page index + 1 (TOP_PAGE_BITS)
static const uint PAINTER_TOP_PAGE_BITS = 20;
// Bits of an alive state holding the brush; the death ticks are above (ALIVE_BRUSH_BITS)
static const uint PAINTER_ALIVE_BRUSH_BITS = 8;
// Pool header words: where each region starts (PoolHeaderWord)
static const uint PAINTER_POOL_PAGE_BASE = 0;
static const uint PAINTER_POOL_STAIN_BASE = 1;
static const uint PAINTER_POOL_ALIVE_BASE = 2;
static const uint PAINTER_POOL_CURVE_BASE = 4;
static const uint PAINTER_POOL_COARSE_BASE = 5;
// Painter header words, from the painter index (PainterHeaderWord)
static const uint PAINTER_HEADER_ORIGIN = 0;
static const uint PAINTER_HEADER_INVERSE_TEXEL = 3;
static const uint PAINTER_HEADER_TOP_DIMENSIONS = 4;
static const uint PAINTER_HEADER_CLOCK = 7;
static const uint PAINTER_HEADER_WORDS = 8;
// Colours per brush curve (CURVE_SAMPLES)
static const uint PAINTER_CURVE_SAMPLES = 256;
// Words per brush curve (BRUSH_CURVE_WORDS)
static const uint PAINTER_BRUSH_CURVE_WORDS = 1 + 2 * PAINTER_CURVE_SAMPLES;
// Brick corners per coarse block axis (COARSE_CORNERS)
static const uint PAINTER_COARSE_CORNERS = PAINTER_PAGE_BRICKS + 1;
static const uint PAINTER_COARSE_BLOCK_WORDS = PAINTER_COARSE_CORNERS * PAINTER_COARSE_CORNERS * PAINTER_COARSE_CORNERS;

struct PainterSample
{
    // Alive layer: glow and heat that change and expire. Add .rgb to emission.
    float4 alive;
    // Stain layer: RGBA8 values that stay until cleared or evicted. What they mean is up to the shader
    // (a colour, a coverage, a scar's proximity); a colour is applied to the material before adding alive.
    float4 stain;
};

float4 _PainterUnpackStain( uint texel )
{
    return float4( texel & 0xff, ( texel >> 8 ) & 0xff, ( texel >> 16 ) & 0xff, texel >> 24 ) / 255.0;
}

float4 _PainterUnpackAlive( uint rg, uint ba )
{
    return float4( f16tof32( rg ), f16tof32( rg >> 16 ), f16tof32( ba ), f16tof32( ba >> 16 ) );
}

// Colour of one alive texel: its brush's curve at its age, the nearest of the curve's samples. Zero
// when the texel holds nothing, has died, or its brush leaves no glow.
float4 _PainterDecodeAlive( uint state, float clock, uint curveBase )
{
    float ticksLeft = float( state >> PAINTER_ALIVE_BRUSH_BITS ) - clock;
    if( state == 0 || ticksLeft <= 0.0 )
    {
        return 0;
    }
    uint brush = state & ( ( 1u << PAINTER_ALIVE_BRUSH_BITS ) - 1 );
    uint curve = curveBase + brush * PAINTER_BRUSH_CURVE_WORDS;
    float samplesPerTick = asfloat( PainterData[curve] );
    if( samplesPerTick <= 0.0 )
    {
        return 0;
    }
    float position = float( PAINTER_CURVE_SAMPLES - 1 ) - ticksLeft * samplesPerTick;
    uint nearest = uint( clamp( position + 0.5, 0.0, float( PAINTER_CURVE_SAMPLES - 1 ) ) );
    return _PainterUnpackAlive( PainterData[curve + 1 + 2 * nearest], PainterData[curve + 2 + 2 * nearest] );
}

// Samples both layers at an object-space position, filtered trilinearly within the brick. Use the
// undisplaced position, or paint drifts with the displacement. Returns zeros where nothing is painted,
// and reads nothing when painterIndex is 0. Costs the header and two index loads, then 8 loads where
// the position has stain paint (or, where its brick's stain was evicted and the painter keeps coarse
// stain, the coarse region's start and 8 corners), and where it has alive paint the clock, the curve
// region's start, and per texel its state and, if alive, its brush's samples per tick and one curve
// sample (two words).
PainterSample PainterSampleVolume( uint painterIndex, float3 posObj )
{
    PainterSample result;
    result.alive = 0;
    result.stain = 0;
    if( painterIndex == 0 )
    {
        return result;
    }

    uint header = painterIndex;
    float3 origin = asfloat( uint3( PainterData[header + PAINTER_HEADER_ORIGIN], PainterData[header + PAINTER_HEADER_ORIGIN + 1], PainterData[header + PAINTER_HEADER_ORIGIN + 2] ) );
    float invTexel = asfloat( PainterData[header + PAINTER_HEADER_INVERSE_TEXEL] );
    uint3 topDimensions = uint3( PainterData[header + PAINTER_HEADER_TOP_DIMENSIONS], PainterData[header + PAINTER_HEADER_TOP_DIMENSIONS + 1], PainterData[header + PAINTER_HEADER_TOP_DIMENSIONS + 2] );

    // Position in texels from the volume origin, then the brick and the position within it ([0, BRICK_SPAN))
    float3 texels = ( posObj - origin ) * invTexel;
    float3 brickF = floor( texels / float( PAINTER_BRICK_SPAN ) );
    if( any( brickF < 0.0 ) )
    {
        return result;
    }
    uint3 brick = uint3( brickF );
    uint3 top = brick / PAINTER_PAGE_BRICKS;
    if( any( top >= topDimensions ) )
    {
        return result;
    }
    uint topStart = header + PAINTER_HEADER_WORDS;
    uint topEntry = PainterData[topStart + top.x + topDimensions.x * ( top.y + topDimensions.y * top.z )];
    uint page = topEntry & ( ( 1u << PAINTER_TOP_PAGE_BITS ) - 1 );
    uint coarse = topEntry >> PAINTER_TOP_PAGE_BITS;
    if( page == 0 )
    {
        return result;
    }
    uint3 inPage = brick % PAINTER_PAGE_BRICKS;
    uint entry = PainterData[PainterData[PAINTER_POOL_PAGE_BASE] + ( page - 1 ) * PAINTER_PAGE_WORDS + inPage.x + PAINTER_PAGE_BRICKS * ( inPage.y + PAINTER_PAGE_BRICKS * inPage.z )];
    if( entry == 0 && coarse == 0 )
    {
        return result;
    }
    uint stainSlot = entry & ( ( 1u << PAINTER_PAGE_ENTRY_SLOT_BITS ) - 1 );
    uint aliveSlot = entry >> PAINTER_PAGE_ENTRY_SLOT_BITS;

    // The 8 texels around the position, all inside the brick thanks to the shared faces
    float3 local = texels - float( PAINTER_BRICK_SPAN ) * brickF;
    uint3 base = min( uint3( local ), PAINTER_BRICK_SPAN - 1 );
    float3 fraction = local - float3( base );
    uint stainStart = stainSlot != 0 ? PainterData[PAINTER_POOL_STAIN_BASE] + ( stainSlot - 1 ) * PAINTER_BRICK_TEXEL_COUNT : 0;
    uint aliveStart = 0;
    float clock = 0.0;
    uint curveBase = 0;
    if( aliveSlot != 0 )
    {
        aliveStart = PainterData[PAINTER_POOL_ALIVE_BASE] + ( aliveSlot - 1 ) * PAINTER_BRICK_TEXEL_COUNT;
        clock = asfloat( PainterData[header + PAINTER_HEADER_CLOCK] );
        curveBase = PainterData[PAINTER_POOL_CURVE_BASE];
    }

    [unroll]
    for( uint corner = 0; corner < 8; ++corner )
    {
        uint3 offset = uint3( corner & 1, ( corner >> 1 ) & 1, corner >> 2 );
        float3 weights = lerp( 1.0 - fraction, fraction, float3( offset ) );
        float weight = weights.x * weights.y * weights.z;
        uint3 coord = base + offset;
        uint texel = coord.x + PAINTER_BRICK_TEXELS * ( coord.y + PAINTER_BRICK_TEXELS * coord.z );
        if( stainSlot != 0 )
        {
            result.stain += weight * _PainterUnpackStain( PainterData[stainStart + texel] );
        }
        if( aliveSlot != 0 )
        {
            result.alive += weight * _PainterDecodeAlive( PainterData[aliveStart + texel], clock, curveBase );
        }
    }

    if( stainSlot == 0 && coarse != 0 )
    {
        // The brick's stain was evicted (or never painted): blend the coarse stain at its 8 corners
        uint coarseStart = PainterData[PAINTER_POOL_COARSE_BASE] + ( coarse - 1 ) * PAINTER_COARSE_BLOCK_WORDS;
        float3 coarseFraction = saturate( local / float( PAINTER_BRICK_SPAN ) );
        [unroll]
        for( uint corner = 0; corner < 8; ++corner )
        {
            uint3 offset = uint3( corner & 1, ( corner >> 1 ) & 1, corner >> 2 );
            float3 weights = lerp( 1.0 - coarseFraction, coarseFraction, float3( offset ) );
            uint3 coord = inPage + offset;
            uint index = coord.x + PAINTER_COARSE_CORNERS * ( coord.y + PAINTER_COARSE_CORNERS * coord.z );
            result.stain += weights.x * weights.y * weights.z * _PainterUnpackStain( PainterData[coarseStart + index] );
        }
    }
    return result;
}

// PainterSampleVolume with both layers multiplied by fade: pass PerObjectPS.PainterFade, which the
// object lowers to 0 as it gets small on screen (passing painter index 0 once it is 0), so the paint
// fades out rather than popping.
PainterSample PainterSampleVolume( uint painterIndex, float3 posObj, float fade )
{
    PainterSample result = PainterSampleVolume( painterIndex, posObj );
    result.alive *= fade;
    result.stain *= fade;
    return result;
}

#endif // CARBON_SPACESCENE_PAINTER_FXH
