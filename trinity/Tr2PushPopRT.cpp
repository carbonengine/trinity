// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "Tr2PushPopRT.h"
#include "Tr2Renderer.h"

Tr2PushPopRT::Tr2PushPopRT( uint32_t slot ) :
	m_renderContext( nullptr ), m_slot( slot )
{
	GetEffectStateManager().PushRenderTarget( slot );
}

Tr2PushPopRT::Tr2PushPopRT( const Tr2TextureAL& rt, uint32_t slot ) :
	m_renderContext( nullptr ), m_slot( slot )
{
	GetEffectStateManager().PushRenderTarget( rt, slot );
}

Tr2PushPopRT::Tr2PushPopRT( Tr2RenderContext& renderContext, uint32_t slot ) :
	m_renderContext( &renderContext ), m_slot( slot )
{
	GetEffectStateManager().PushRenderTarget( slot );
}

Tr2PushPopRT::Tr2PushPopRT( const Tr2TextureAL& rt, Tr2RenderContext& renderContext, uint32_t slot ) :
	m_renderContext( &renderContext ), m_slot( slot )
{
	GetEffectStateManager().PushRenderTarget( rt, slot );
}

Tr2PushPopRT::~Tr2PushPopRT()
{
	GetEffectStateManager().PopRenderTarget( m_slot );
}
