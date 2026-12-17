// Copyright © 2026 CCP ehf.

#pragma once

#include <ITr2AudGeometry2.h>

BLUE_DECLARE( TriGeometryRes );
BLUE_DECLARE_INTERFACE( IEveSpaceObject2 );

// The eveAudioOcclusionMinSize setting in meters, 0 (no limit) when not positive. A mesh's size is the middle side of
// its world bounding box, so long thin meshes count as small. Meshes with unset bounds always pass.
float GetEveAudioOcclusionMinSize();

// The space object's audio transmission loss, or TR2_AUD_DEFAULT_TRANSMISSION_LOSS without one or when it is NaN.
float GetEveAudioTransmissionLoss( const IEveSpaceObject2* spaceObject );

// Represents one instance of a mesh's audio geometry in carbon-audio and keeps its transform up to date.
class EveAudioOccluder
{
public:
	EveAudioOccluder();
	~EveAudioOccluder();

	EveAudioOccluder( EveAudioOccluder&& other ) noexcept;
	EveAudioOccluder& operator=( EveAudioOccluder&& other ) noexcept;
	EveAudioOccluder( const EveAudioOccluder& ) = delete;
	EveAudioOccluder& operator=( const EveAudioOccluder& ) = delete;

	// Registers the mesh once its audio geometry is loaded and registers it again when the resource reloads or
	// transmissionLoss changes. Releases when there is nothing to register or the mesh is smaller than
	// GetEveAudioOcclusionMinSize().
	// Reads the resource, so call it from the main thread.
	void Update( ITr2AudGeometry2* audio, TriGeometryRes* geometry, unsigned int meshIndex, const Matrix& worldTransform, float transmissionLoss );

	// Moves the registered instance. Does not touch the resource.
	void SetTransform( const Matrix& worldTransform );

	void Release();

	// Returns carbon-audio's geometry object, or null when carbon-audio is not loaded.
	static ITr2AudGeometry2Ptr CreateAudioGeometry();

private:
	ITr2AudGeometry2Ptr m_audio;
	uint64_t m_instanceId;
	// 0 while not registered
	uint64_t m_geometrySetId = 0;
	Matrix m_transform = IdentityMatrix();
	float m_transmissionLoss = TR2_AUD_DEFAULT_TRANSMISSION_LOSS;
};
