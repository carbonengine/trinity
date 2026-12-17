// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "Tr2PushPopDS.h"
#include "Tr2Renderer.h"

Tr2PushPopDS::Tr2PushPopDS() :
	m_renderContext( nullptr )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	GetEffectStateManager( renderContext.GetRenderContext() ).PushDepthStencilBuffer();
}

Tr2PushPopDS::Tr2PushPopDS( const Tr2TextureAL& ds ) :
	m_renderContext( nullptr )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	GetEffectStateManager( renderContext.GetRenderContext() ).PushDepthStencilBuffer( ds );
}

Tr2PushPopDS::Tr2PushPopDS( Tr2RenderContext& renderContext ) :
	m_renderContext( &renderContext )
{
	GetEffectStateManager( renderContext ).PushDepthStencilBuffer();
}

Tr2PushPopDS::Tr2PushPopDS( const Tr2TextureAL& ds, Tr2RenderContext& renderContext ) :
	m_renderContext( &renderContext )
{
	GetEffectStateManager( renderContext ).PushDepthStencilBuffer( ds );
}

Tr2PushPopDS::~Tr2PushPopDS()
{
	if( m_renderContext )
	{
		GetEffectStateManager( *m_renderContext ).PopDepthStencilBuffer();
	}
	else
	{
		USE_MAIN_THREAD_RENDER_CONTEXT();
		GetEffectStateManager( renderContext.GetRenderContext() ).PopDepthStencilBuffer();
	}
}
