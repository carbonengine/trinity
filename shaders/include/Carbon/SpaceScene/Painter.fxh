// Copyright © 2026 CCP ehf.

#ifndef CARBON_SPACESCENE_PAINTER_FXH
#define CARBON_SPACESCENE_PAINTER_FXH

// Samples the paint a Tr2Painter holds for the object being drawn. Give the painter to the object
// (EveSpaceObject2 or EveEffectRoot2 painter attribute), which puts its index in PerObjectPS.PainterIndex
// and its fade by size on screen in PerObjectPS.PainterFade, then call
// PainterSampleVolume( PerObjectPS.PainterIndex, position, PerObjectPS.PainterFade ). Nothing needs
// binding: PainterData is registered by the engine.
//
// Layout of PainterData, in words (must match Tr2PainterLayout in trinity/Tr2PainterPool.h):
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

// Colours per brush curve (Tr2PainterLayout::CURVE_SAMPLES)
static const uint PAINTER_CURVE_SAMPLES = 256;
// Words per brush curve (Tr2PainterLayout::BRUSH_CURVE_WORDS)
static const uint PAINTER_BRUSH_CURVE_WORDS = 1 + 2 * PAINTER_CURVE_SAMPLES;
// Brick corners per coarse block axis (Tr2PainterLayout::COARSE_CORNERS)
static const uint PAINTER_COARSE_CORNERS = 9;
static const uint PAINTER_COARSE_BLOCK_WORDS = PAINTER_COARSE_CORNERS * PAINTER_COARSE_CORNERS * PAINTER_COARSE_CORNERS;
// Bits of a top-level table entry holding page index + 1 (Tr2PainterLayout::TOP_PAGE_BITS)
static const uint PAINTER_TOP_PAGE_BITS = 20;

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
    float ticksLeft = float( state >> 8 ) - clock;
    if( state == 0 || ticksLeft <= 0.0 )
    {
        return 0;
    }
    uint curve = curveBase + ( state & 0xff ) * PAINTER_BRUSH_CURVE_WORDS;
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

    float3 origin = asfloat( uint3( PainterData[painterIndex], PainterData[painterIndex + 1], PainterData[painterIndex + 2] ) );
    float invTexel = asfloat( PainterData[painterIndex + 3] );
    uint3 topDimensions = uint3( PainterData[painterIndex + 4], PainterData[painterIndex + 5], PainterData[painterIndex + 6] );

    // Position in texels from the volume origin, then the brick and the position within it ([0, 7))
    float3 texels = ( posObj - origin ) * invTexel;
    float3 brickF = floor( texels / 7.0 );
    if( any( brickF < 0.0 ) )
    {
        return result;
    }
    uint3 brick = uint3( brickF );
    uint3 top = brick / 8;
    if( any( top >= topDimensions ) )
    {
        return result;
    }
    uint topStart = painterIndex + 8;
    uint topEntry = PainterData[topStart + top.x + topDimensions.x * ( top.y + topDimensions.y * top.z )];
    uint page = topEntry & ( ( 1u << PAINTER_TOP_PAGE_BITS ) - 1 );
    uint coarse = topEntry >> PAINTER_TOP_PAGE_BITS;
    if( page == 0 )
    {
        return result;
    }
    uint3 inPage = brick % 8;
    uint entry = PainterData[PainterData[0] + ( page - 1 ) * 512 + inPage.x + 8 * ( inPage.y + 8 * inPage.z )];
    if( entry == 0 && coarse == 0 )
    {
        return result;
    }
    uint stainSlot = entry & 0xffff;
    uint aliveSlot = entry >> 16;

    // The 8 texels around the position, all inside the brick thanks to the shared faces
    float3 local = texels - 7.0 * brickF;
    uint3 base = min( uint3( local ), 6 );
    float3 fraction = local - float3( base );
    uint stainStart = stainSlot != 0 ? PainterData[1] + ( stainSlot - 1 ) * 512 : 0;
    uint aliveStart = 0;
    float clock = 0.0;
    uint curveBase = 0;
    if( aliveSlot != 0 )
    {
        aliveStart = PainterData[2] + ( aliveSlot - 1 ) * 512;
        clock = asfloat( PainterData[painterIndex + 7] );
        curveBase = PainterData[4];
    }

    [unroll]
    for( uint corner = 0; corner < 8; ++corner )
    {
        uint3 offset = uint3( corner & 1, ( corner >> 1 ) & 1, corner >> 2 );
        float3 weights = lerp( 1.0 - fraction, fraction, float3( offset ) );
        float weight = weights.x * weights.y * weights.z;
        uint3 coord = base + offset;
        uint texel = coord.x + 8 * ( coord.y + 8 * coord.z );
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
        uint coarseStart = PainterData[5] + ( coarse - 1 ) * PAINTER_COARSE_BLOCK_WORDS;
        float3 coarseFraction = saturate( local / 7.0 );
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
