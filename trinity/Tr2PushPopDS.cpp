// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "Tr2PushPopDS.h"
#include "Tr2Renderer.h"

Tr2PushPopDS::Tr2PushPopDS() :
	m_renderContext( nullptr )
{
	GetEffectStateManager().PushDepthStencilBuffer();
}

Tr2PushPopDS::Tr2PushPopDS( const Tr2TextureAL& ds ) :
	m_renderContext( nullptr )
{
	GetEffectStateManager().PushDepthStencilBuffer( ds );
}

Tr2PushPopDS::Tr2PushPopDS( Tr2RenderContext& renderContext ) :
	m_renderContext( &renderContext )
{
	GetEffectStateManager().PushDepthStencilBuffer();
}

Tr2PushPopDS::Tr2PushPopDS( const Tr2TextureAL& ds, Tr2RenderContext& renderContext ) :
	m_renderContext( &renderContext )
{
	GetEffectStateManager().PushDepthStencilBuffer( ds );
}

Tr2PushPopDS::~Tr2PushPopDS()
{
	GetEffectStateManager().PopDepthStencilBuffer();
}
