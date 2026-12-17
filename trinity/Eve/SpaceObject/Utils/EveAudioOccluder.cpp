// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "EveAudioOccluder.h"
#include "Eve/IEveSpaceObject2.h"
#include "Resources/TriGeometryRes.h"
#include "TriSettingsRegistrar.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

static float s_eveAudioOcclusionMinSize = 500.0f;
TRI_REGISTER_SETTING( "eveAudioOcclusionMinSize", s_eveAudioOcclusionMinSize );

static std::atomic<uint64_t> s_nextInstanceId{ 1 };

float GetEveAudioOcclusionMinSize()
{
	if( s_eveAudioOcclusionMinSize > 0.0f )
	{
		return s_eveAudioOcclusionMinSize;
	}
	return 0.0f;
}

float GetEveAudioTransmissionLoss( const IEveSpaceObject2* spaceObject )
{
	if( !spaceObject || std::isnan( spaceObject->GetAudioTransmissionLoss() ) )
	{
		return TR2_AUD_DEFAULT_TRANSMISSION_LOSS;
	}
	return spaceObject->GetAudioTransmissionLoss();
}

static float OccluderSize( const Tr2AudGeometryData& data, const Matrix& m )
{
	const Vector3 box = data.m_maxBounds - data.m_minBounds;
	const bool hasBounds = box.x >= 0.0f && box.y >= 0.0f && box.z >= 0.0f;
	if( !hasBounds )
	{
		return std::numeric_limits<float>::max();
	}

	float sides[3] = {
		box.x * Length( Vector3( m._11, m._12, m._13 ) ),
		box.y * Length( Vector3( m._21, m._22, m._23 ) ),
		box.z * Length( Vector3( m._31, m._32, m._33 ) ),
	};
	std::sort( sides, sides + 3 );
	return sides[1];
}

EveAudioOccluder::EveAudioOccluder() :
	m_instanceId( s_nextInstanceId++ )
{
}

EveAudioOccluder::~EveAudioOccluder()
{
	Release();
}

EveAudioOccluder::EveAudioOccluder( EveAudioOccluder&& other ) noexcept :
	m_audio( other.m_audio ),
	m_instanceId( other.m_instanceId ),
	m_geometrySetId( other.m_geometrySetId ),
	m_transform( other.m_transform ),
	m_transmissionLoss( other.m_transmissionLoss )
{
	// The registration moved with the instance ID, so the other one needs its own.
	other.m_instanceId = s_nextInstanceId++;
	other.m_geometrySetId = 0;
}

EveAudioOccluder& EveAudioOccluder::operator=( EveAudioOccluder&& other ) noexcept
{
	if( this != &other )
	{
		Release();
		// The registration belongs to the instance ID, so the IDs swap and both stay unique.
		std::swap( m_instanceId, other.m_instanceId );
		m_audio = other.m_audio;
		m_geometrySetId = other.m_geometrySetId;
		m_transform = other.m_transform;
		m_transmissionLoss = other.m_transmissionLoss;
		other.m_geometrySetId = 0;
	}
	return *this;
}

ITr2AudGeometry2Ptr EveAudioOccluder::CreateAudioGeometry()
{
	ITr2AudGeometry2Ptr audio;
	BeClasses->CreateInstanceFromName( "AudGeometry", BlueInterfaceIID<ITr2AudGeometry2>(), reinterpret_cast<void**>( &audio.p ) );
	return audio;
}

void EveAudioOccluder::Update( ITr2AudGeometry2* audio, TriGeometryRes* geometry, unsigned int meshIndex, const Matrix& worldTransform, float transmissionLoss )
{
	const AudioGeometryResData* audioGeometry = nullptr;
	if( audio && geometry && geometry->IsGood() )
	{
		audioGeometry = geometry->GetAudioGeometry( meshIndex );
	}

	if( !audioGeometry || OccluderSize( audioGeometry->m_data, worldTransform ) < GetEveAudioOcclusionMinSize() )
	{
		Release();
		return;
	}

	if( m_geometrySetId == audioGeometry->m_id && m_audio.p == audio && m_transmissionLoss == transmissionLoss )
	{
		SetTransform( worldTransform );
		return;
	}

	if( m_audio.p != audio )
	{
		Release();
	}

	m_audio = audio;
	m_geometrySetId = audioGeometry->m_id;
	m_transform = worldTransform;
	m_transmissionLoss = transmissionLoss;
	m_audio->SetGeometry( m_geometrySetId, m_instanceId, audioGeometry->m_data, worldTransform, transmissionLoss );
}

void EveAudioOccluder::SetTransform( const Matrix& worldTransform )
{
	if( m_geometrySetId != 0 && m_transform != worldTransform )
	{
		m_transform = worldTransform;
		m_audio->SetGeometryTransform( m_geometrySetId, m_instanceId, worldTransform );
	}
}

void EveAudioOccluder::Release()
{
	if( m_geometrySetId != 0 )
	{
		m_audio->RemoveGeometry( m_geometrySetId, m_instanceId );
		m_geometrySetId = 0;
	}
	m_audio = nullptr;
}
