// Copyright © 2026 CCP ehf.

// Tr2Painter's debug renderer drawing

#include "StdAfx.h"
#include "Tr2Painter.h"
#include "Tr2DebugRenderer.h"
#include "Tr2Renderer.h"

using namespace Tr2PainterLayout;

namespace
{
// The painter's box, and every brick holding paint, coloured by what it holds (BrickKind), with a label giving the
// texel, brick and page sizes and the counts
constexpr const char* OPTION_BRICKS = "Painter Bricks";
// Every texel holding paint, as a small cross in its glow colour while it glows, otherwise its stain colour, dimmer
// where there is less of it
constexpr const char* OPTION_TEXELS = "Painter Texels";
// The bricks the surface passes through, which are all that can take paint
constexpr const char* OPTION_SURFACE = "Painter Surface";

// Most brick boxes (painted and surface bricks share them), and most texels, drawn per painter and frame, nearest the
// camera first
constexpr size_t MAX_BOXES = 16384;
constexpr uint32_t MAX_TEXELS = 16384;

enum BrickKind : uint32_t
{
	KIND_STAIN,
	KIND_ALIVE,
	KIND_STAIN_AND_ALIVE,
	// Only the coarse corners are left of evicted stain
	KIND_EVICTED,
	KIND_SURFACE,
};
// ARGB, by BrickKind: blue, orange, yellow, grey, green
constexpr uint32_t KIND_COLORS[] = { 0xff3090ff, 0xffff7000, 0xffffe000, 0xff909090, 0xff30c060 };
constexpr uint32_t BOUNDS_COLOR = 0xffc0c0c0;
constexpr uint32_t LABEL_COLOR = 0xffffffff;

/**
 * @brief A debug colour, drawn dimmer where geometry is in front of it, so bricks inside the target still show.
 */
Tr2DebugColor DebugColor( const Color& front )
{
	return Tr2DebugColor( front, Color( front.r * 0.35f, front.g * 0.35f, front.b * 0.35f, front.a ) );
}

/**
 * @brief The colour a texel's cross is drawn in: its glow while it glows, otherwise its stain, at full saturation (a
 * coverage without colour is white) and dimmer where there is less of it.
 */
Color DebugTexelColor( const Vector4& glow, uint32_t stain )
{
	float rgb[3];
	float amount;
	if( glow.x > 0.0f || glow.y > 0.0f || glow.z > 0.0f )
	{
		rgb[0] = glow.x;
		rgb[1] = glow.y;
		rgb[2] = glow.z;
		amount = 1.0f;
	}
	else
	{
		Vector4 value = UnpackStain( stain );
		rgb[0] = value.x;
		rgb[1] = value.y;
		rgb[2] = value.z;
		amount = std::max( { value.x, value.y, value.z, value.w } );
	}
	float peak = std::max( { rgb[0], rgb[1], rgb[2] } );
	float brightness = 0.3f + 0.7f * std::min( std::max( amount, 0.0f ), 1.0f );
	for( auto& c : rgb )
	{
		c = ( peak > 0.0f ? c / peak : 1.0f ) * brightness;
	}
	return Color( rgb[0], rgb[1], rgb[2], 1.0f );
}
}

void Tr2Painter::GetDebugOptions( std::set<std::string>& options )
{
	options.insert( OPTION_BRICKS );
	options.insert( OPTION_TEXELS );
	options.insert( OPTION_SURFACE );
}

void Tr2Painter::RenderDebugInfo( ITr2DebugRenderer2& renderer, IRoot* owner, const Matrix& objectToWorld )
{
	bool showBricks = renderer.HasOption( owner, OPTION_BRICKS );
	bool showTexels = renderer.HasOption( owner, OPTION_TEXELS );
	bool showSurface = renderer.HasOption( owner, OPTION_SURFACE );
	if( !m_grid.valid || !( showBricks || showTexels || showSurface ) )
	{
		return;
	}
	Tr2DebugObjectReference reference( owner );
	float span = m_grid.GetBrickSpan();

	// Only bricks in view are drawn, nearest the camera first, so the caps leave out what is furthest away. Only the
	// side planes are tested: together they reject what is behind the camera, and the near and far planes depend on
	// the depth convention, which the scene reverses for debug drawing
	Vector4 planes[4];
	for( size_t i = 0; i < 4; ++i )
	{
		Vector4 plane;
		Tr2Renderer::GetFrustumPlane( i + 1, plane );
		float length = std::sqrt( plane.x * plane.x + plane.y * plane.y + plane.z * plane.z );
		// Without a camera the planes are zero, and nothing is culled
		planes[i] = length > 0.0f ? Vector4( plane.x / length, plane.y / length, plane.z / length, plane.w / length ) : plane;
	}
	Vector3 eye = Tr2Renderer::GetViewPosition();
	float scale = std::max( { Length( TransformNormal( Vector3( 1.0f, 0.0f, 0.0f ), objectToWorld ) ),
							  Length( TransformNormal( Vector3( 0.0f, 1.0f, 0.0f ), objectToWorld ) ),
							  Length( TransformNormal( Vector3( 0.0f, 0.0f, 1.0f ), objectToWorld ) ) } );
	float radius = 0.5f * std::sqrt( 3.0f ) * span * scale;

	struct DebugBrick
	{
		float distance2;
		uint32_t key;
		BrickKind kind;
	};
	auto nearer = []( const DebugBrick& a, const DebugBrick& b ) { return a.distance2 < b.distance2; };
	// Adds a brick, with its distance from the camera, if it is in view
	auto addInView = [&]( std::vector<DebugBrick>& list, uint32_t key, BrickKind kind ) {
		uint32_t b[3];
		m_grid.BrickCoord( key, b );
		Vector3 centre = TransformCoord( m_grid.origin + Vector3( b[0] + 0.5f, b[1] + 0.5f, b[2] + 0.5f ) * span, objectToWorld );
		for( const auto& plane : planes )
		{
			if( plane.x * centre.x + plane.y * centre.y + plane.z * centre.z + plane.w < -radius )
			{
				return;
			}
		}
		Vector3 offset = centre - eye;
		list.push_back( { Dot( offset, offset ), key, kind } );
	};

	// Painted bricks in view, for their boxes and their texels
	std::vector<DebugBrick> painted;
	if( showBricks || showTexels )
	{
		painted.reserve( m_bricks.size() );
		for( const auto& [key, brick] : m_bricks )
		{
			bool stain = brick.layers[STAIN].texels != nullptr;
			bool alive = brick.layers[ALIVE].texels != nullptr;
			addInView( painted, key, stain ? ( alive ? KIND_STAIN_AND_ALIVE : KIND_STAIN ) : KIND_ALIVE );
		}
	}

	// Painted and surface boxes share the cap, so near the camera both show
	size_t boxesInView = 0;
	size_t boxesDrawn = 0;
	if( showBricks || showSurface )
	{
		if( showBricks )
		{
			renderer.DrawBox( reference, objectToWorld, m_boundsMin, m_boundsMax, ITr2DebugRenderer2::Wireframe, DebugColor( Color( BOUNDS_COLOR ) ) );
		}
		std::vector<DebugBrick> boxes;
		if( showBricks )
		{
			boxes = painted;
			// Where stain was evicted, shaders blend the coarse corners; a brick that still glows is drawn as painted
			m_coarse.GetEvicted().ForEach( [&]( uint32_t top, uint32_t local ) {
				auto key = m_grid.PageBrickKey( top, local );
				if( !m_bricks.count( key ) )
				{
					addInView( boxes, key, KIND_EVICTED );
				}
			} );
		}
		auto list = m_surface.GetList();
		if( showSurface && list )
		{
			list->bricks.ForEach( [&]( uint32_t top, uint32_t local ) {
				auto key = m_grid.PageBrickKey( top, local );
				// A brick drawn as painted or evicted isn't drawn again
				if( !( showBricks && ( m_bricks.count( key ) || m_coarse.GetEvicted().Contains( top, local ) ) ) )
				{
					addInView( boxes, key, KIND_SURFACE );
				}
			} );
		}
		boxesInView = boxes.size();
		boxesDrawn = std::min( boxes.size(), MAX_BOXES );
		if( boxesDrawn < boxes.size() )
		{
			std::nth_element( boxes.begin(), boxes.begin() + boxesDrawn, boxes.end(), nearer );
		}
		for( size_t i = 0; i < boxesDrawn; ++i )
		{
			uint32_t b[3];
			m_grid.BrickCoord( boxes[i].key, b );
			Vector3 lo = m_grid.origin + Vector3( float( b[0] ), float( b[1] ), float( b[2] ) ) * span;
			renderer.DrawBox( reference, objectToWorld, lo, lo + Vector3( span, span, span ), ITr2DebugRenderer2::Wireframe, DebugColor( Color( KIND_COLORS[boxes[i].kind] ) ) );
		}
	}

	uint32_t texels = 0;
	size_t texelBricks = 0;
	bool texelsCapped = false;
	if( showTexels )
	{
		// Crosses a fifth of a texel each way, along the painter's axes
		float texel = m_grid.texel;
		Vector3 arms[3] = {
			TransformNormal( Vector3( 0.2f * texel, 0.0f, 0.0f ), objectToWorld ),
			TransformNormal( Vector3( 0.0f, 0.2f * texel, 0.0f ), objectToWorld ),
			TransformNormal( Vector3( 0.0f, 0.0f, 0.2f * texel ), objectToWorld ),
		};
		float nowTicks = ToTicks( Tr2PainterPool::Get().GetPaintTime() );
		Vector4 none( 0.0f, 0.0f, 0.0f, 0.0f );
		std::sort( painted.begin(), painted.end(), nearer );
		for( const auto& entry : painted )
		{
			if( texelsCapped )
			{
				break;
			}
			const auto& brick = m_bricks.find( entry.key )->second;
			const Texels* stain = brick.layers[STAIN].texels.get();
			const Texels* alive = brick.layers[ALIVE].texels.get();
			uint32_t b[3];
			m_grid.BrickCoord( entry.key, b );
			++texelBricks;
			// Texels on a face shared with a painted neighbour are drawn by the neighbour
			bool shared[3];
			for( int c = 0; c < 3; ++c )
			{
				uint32_t n[3] = { b[0], b[1], b[2] };
				++n[c];
				shared[c] = n[c] < m_grid.bricks[c] && m_bricks.count( m_grid.BrickKey( n[0], n[1], n[2] ) );
			}
			for( uint32_t k = 0; k < BRICK_TEXELS && !texelsCapped; ++k )
			{
				for( uint32_t j = 0; j < BRICK_TEXELS && !texelsCapped; ++j )
				{
					for( uint32_t i = 0; i < BRICK_TEXELS; ++i )
					{
						if( ( shared[0] && i == BRICK_SPAN ) || ( shared[1] && j == BRICK_SPAN ) || ( shared[2] && k == BRICK_SPAN ) )
						{
							continue;
						}
						auto index = TexelIndex( i, j, k );
						uint32_t stainTexel = stain ? ( *stain )[index] : 0;
						Vector4 glow = alive ? EvaluateAliveTexel( ( *alive )[index], nowTicks ) : none;
						if( stainTexel == 0 && !( glow.x > 0.0f || glow.y > 0.0f || glow.z > 0.0f ) )
						{
							continue;
						}
						if( texels >= MAX_TEXELS )
						{
							texelsCapped = true;
							break;
						}
						Vector3 position = m_grid.origin + Vector3( float( b[0] * BRICK_SPAN + i ), float( b[1] * BRICK_SPAN + j ), float( b[2] * BRICK_SPAN + k ) ) * texel;
						Vector3 centre = TransformCoord( position, objectToWorld );
						Tr2DebugColor color( DebugTexelColor( glow, stainTexel ) );
						for( const auto& arm : arms )
						{
							renderer.DrawLine( reference, centre - arm, centre + arm, color );
						}
						++texels;
					}
				}
			}
		}
	}

	// Sizes in metres: object units are metresPerUnit metres
	float texelM = m_grid.texel * m_metresPerUnit;
	bool building = m_surface.GetState() == Tr2PainterSurface::State::BUILDING;
	char surface[64];
	if( auto list = m_surface.GetList() )
	{
		snprintf( surface, sizeof( surface ), "%u bricks, %u buried%s", list->brickCount, list->buriedCount, building ? ", rebuilding" : "" );
	}
	else
	{
		snprintf( surface, sizeof( surface ), "%s", building ? "building" : m_surface.GetState() != Tr2PainterSurface::State::NONE ? "not built yet" : "none" );
	}
	std::string drawn;
	if( showBricks || showSurface )
	{
		drawn += " | drew " + std::to_string( boxesDrawn ) + " of " + std::to_string( boxesInView ) + " boxes in view";
	}
	if( showTexels )
	{
		drawn += " | drew " + std::to_string( texels ) + " texels from the nearest " + std::to_string( texelBricks ) + " of " +
				 std::to_string( painted.size() ) + " painted bricks in view";
	}
	renderer.DrawText(
		TRI_DBG_FONT_SMALL,
		TransformCoord( m_boundsMax, objectToWorld ),
		Color( LABEL_COLOR ),
		"Painter: texel %.3g m, brick %.3g m, page %.3g m | %u bricks (%u stain, %u glow, %u evicted), %u coarse blocks | surface %s%s",
		texelM,
		texelM * BRICK_SPAN,
		texelM * BRICK_SPAN * PAGE_BRICKS,
		uint32_t( m_bricks.size() ),
		m_layerBrickCount[STAIN],
		m_layerBrickCount[ALIVE],
		m_coarse.GetEvicted().Count(),
		m_coarse.GetBlockCount(),
		surface,
		drawn.c_str() );
}
