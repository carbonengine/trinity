// Copyright © 2026 CCP ehf.

#pragma once

#include "Eve/EveComponentRegistry.h"

/**
 * @brief A mesh with a painter of its own. Registered as a component while it is displayed and paintable.
 */
BLUE_INTERFACE( ITr2Paintable ) :
	public IRoot
{
	/**
	 * @brief Gives the painter the mesh's box, scale and root-to-mesh matrix as they are now (Tr2Painter::UpdateOwner).
	 * Called every frame by Tr2PainterPool::UpdateForFrame, on the main thread after the objects' updates.
	 */
	virtual void UpdatePainter() = 0;
};

REGISTER_COMPONENT_TYPE( "Paintable", ITr2Paintable );
