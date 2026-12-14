// Copyright © 2026 Fenris Creations ehf.

#pragma once
#ifndef IEveAudioOccluderOwner_H
#define IEveAudioOccluderOwner_H

#include "Eve/EveComponentRegistry.h"

/// An entity that owns audio geometry. The scene updates the owners in its component registry once
/// per frame, after the objects have updated. Hidden objects are not registered, so they have no
/// audio geometry.
struct IEveAudioOccluderOwner
{
	/// @brief Registers or moves the owner's audio geometry. Removes it when the owner was not
	/// updated since the last call. Call once per frame.
	virtual void UpdateAudioGeometry() = 0;
};

REGISTER_COMPONENT_TYPE( "AudioOccluderOwner", IEveAudioOccluderOwner );

#endif
