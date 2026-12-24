// Copyright © 2023 CCP ehf.

#pragma once
#ifndef EveSpaceObject2_H
#define EveSpaceObject2_H


#include "ITr2BoundingBox.h"
#include "include/ITriTargetable.h"
#include "TriRenderBatch.h"

#include "Eve/IEveAudioOccluderOwner.h"
#include "Eve/IEveShadowCaster.h"
#include "Tr2PerObjectData.h"
#include "ITr2Renderable.h"
#include "Eve/IEveSpaceObject2.h"
#include "IWorldPosition.h"
#include "Eve/IEveTransform.h"
#include "Utilities/Vector3d.h"
#include "Tr2PersistentPerObjectData.h"
#include "Tr2ShLightingManager.h"
#include "Eve/SpaceObject/Attachments/EveMeshOverlayEffect.h"
#include "Eve/SpaceObject/Attachments/EveSpaceObjectDecal.h"
#include "Eve/SpaceObject/Attachments/EveImpactOverlay.h"
#include "Eve/SpaceObject/Children/EveSpaceObjectChild.h"
#include "Eve/SpaceObject/Children/IEveEffectChildrenOwner.h"
#include "Eve/SpaceObject/Children/IEveInheritPropertiesOwner.h"
#include "Eve/SpaceObject/Attachments/IEveSpaceObjectDecalOwner.h"
#include "Eve/SpaceObject/Attachments/Sets/IEveSpaceObjectAttachmentOwner.h"
#include "Eve/SpaceObject/Utils/EveLocatorSets.h"
#include "Tr2ImpostorManager.h"
#include "Tr2DebugRenderer.h"
#include "ITr2CurveSetOwner.h"
#include "Shader/IShaderConfigurer.h"
#include "ITr2SoundEmitterOwner.h"
#include "Controllers/ITr2ControllerOwner.h"
#include "Eve/EveEntity.h"
#include "Lights/ITr2LightOwner.h"
#include "Tr2GrannyAnimation.h"
#include "Raytracing/Tr2RaytracingManager.h"
#include "Tr2RingBuffer.h"
#include <ITr2AudGeometry.h>
#include "Eve/SpaceObject/Utils/EveAudioOccluder.h"

#include <ITriFunction.h>
#include <atomic>


// consts
#define EVE_SPACEOBJECT_DIRT_LEVEL_DEFAULT ( 0.f )
#define EVE_SPACEOBJECT_CUSTOWMASK_MAX ( 2 )

extern const BlueSharedString DAMAGE_LOCATOR_SET_NAME;

// forwards
BLUE_DECLARE_INTERFACE( IEveSpaceObject2 );
BLUE_DECLARE( EveSpaceObject2 );
BLUE_DECLARE_VECTOR( EveSpaceObject2 );
BLUE_DECLARE( TriGeometryRes );
BLUE_DECLARE( Tr2MeshBase );
BLUE_DECLARE( Tr2MeshArea );
BLUE_DECLARE_VECTOR( Tr2MeshArea );
BLUE_DECLARE( EveLocator2 );
BLUE_DECLARE_VECTOR( EveLocator2 );
BLUE_DECLARE( EveTransform );
BLUE_DECLARE( EveCustomMask );
BLUE_DECLARE_VECTOR( EveCustomMask );
BLUE_DECLARE( TriCurveSet );
BLUE_DECLARE_VECTOR( TriCurveSet );
BLUE_DECLARE( EveLocatorSets );
BLUE_DECLARE_VECTOR( EveLocatorSets );
BLUE_DECLARE( TriObserverLocal );
BLUE_DECLARE_VECTOR( TriObserverLocal );
BLUE_DECLARE( EveChildInheritProperties );

BLUE_DECLARE( Tr2GPUParticleEmitter );
BLUE_DECLARE_VECTOR( Tr2GPUParticleEmitter );

BLUE_DECLARE( Tr2BindingVector3 );

BLUE_DECLARE( Tr2Light );
BLUE_DECLARE_VECTOR( Tr2Light );

BLUE_DECLARE( Tr2ExternalParameter );
BLUE_DECLARE_VECTOR( Tr2ExternalParameter );

BLUE_DECLARE_INTERFACE( ITr2Controller );
BLUE_DECLARE_IVECTOR( ITr2Controller );

BLUE_DECLARE_INTERFACE( IEveSpaceObjectAttachment );
BLUE_DECLARE_IVECTOR( IEveSpaceObjectAttachment );

BLUE_DECLARE_INTERFACE( IEveSpaceObjectAttachmentOwner );
BLUE_DECLARE_INTERFACE( ITr2LightOwner );

class TriFrustum;
struct Locator;

// --------------------------------------------------------------------------------
// Description:
//   This struct holds the per vs data for spaceobjects, excluding bones.
// --------------------------------------------------------------------------------
struct EveSpaceObjectVSData
{
	Matrix worldTransform;
	Matrix worldTransformLast;
	Matrix invWorldTransform;
	Vector4 shipData;
	Vector4 clipData;
	Vector4 ellpsoidRadii;
	Vector4 ellpsoidCenter;
	Matrix customMaskMatrix[EVE_SPACEOBJECT_CUSTOWMASK_MAX];
	Vector4 customMaskData[EVE_SPACEOBJECT_CUSTOWMASK_MAX];
	uint32_t boneOffsets[4];
	uint32_t morphTargetVertexDataOffset;
	uint32_t morphTargetAnimationDataOffset;
	uint32_t activeMorphTargetsCount;
	uint32_t bakedMorphTargetVertexDataOffset;
	Vector4 customData = { 0, 0, 0, 0 };
};

// --------------------------------------------------------------------------------
// Description:
//   This struct holds the per s data for spaceobjects.
// --------------------------------------------------------------------------------
struct EveSpaceObjectPSData
{
	Matrix worldTransform;
	Matrix worldTransformLast;
	Matrix invWorldTransform;
	Vector4 shipData;
	Vector3 clipSphereCenter;
	float clipRadiusSq;
	float clipRadius2Sq;
	float impactDataOffset;
	float clipSphereFactor2;
	float clipSphereFactor;
	Vector4 shLightingCoefficients[Tr2ShLightingManager::PACKED_COEFFICIENT_COUNT];
	Vector4 customMaskMaterialIDs[EVE_SPACEOBJECT_CUSTOWMASK_MAX];
	Vector4 customMaskTargets[EVE_SPACEOBJECT_CUSTOWMASK_MAX];
	Vector4 customMaskClamps;
	Vector4 screenSize;

	Vector4 customData = { 0, 0, 0, 0 };
};

struct EveSpacePerObjectData
{
	Matrix worldTransform = IdentityMatrix();
	Matrix worldTransformLast = IdentityMatrix();
	Matrix invWorldTransform = IdentityMatrix();
	Vector4 shipData = Vector4( 0, 0, 0, 0 );

	Vector3 clipSphereCenter = Vector3( 0, 0, 0 );
	float clipRadiusSq = 0.0f;

	float clipRadius2Sq = 0.0f;
	float impactDataOffset = 0.0f;
	float clipSphereFactor2 = 0.0f;
	float clipSphereFactor = 0.0f;

	Vector4 ellpsoidRadii = Vector4( 0, 0, 0, 0 );
	Vector4 ellpsoidCenter = Vector4( 0, 0, 0, 0 );
	Matrix customMaskMatrix[EVE_SPACEOBJECT_CUSTOWMASK_MAX] = {};
	Vector4 customMaskData[EVE_SPACEOBJECT_CUSTOWMASK_MAX] = {};
	Vector4 customMaskMaterialIDs[EVE_SPACEOBJECT_CUSTOWMASK_MAX] = {};
	Vector4 customMaskTargets[EVE_SPACEOBJECT_CUSTOWMASK_MAX] = {};
	Vector4 customMaskClamps = Vector4( 0, 0, 0, 0 );

	uint32_t boneOffsets[4] = { 0, 0, 0, 0 };
	Vector4 customData = { 0, 0, 0, 0 };

	Vector4 shLighting[7] = {};
};

struct LocatorSourceRange
{
	int32_t start;
	int32_t count;
	const class EveSpaceObjectChild* owner;
	uint32_t partTag;
	Matrix childToObject = IdentityMatrix();
};

struct DamageFilterOccluder
{
	TriGeometryResPtr geometry;
	Matrix fromObject;
	uint32_t areaStart = 0;
	uint32_t areaCount = 0;
};

// ---------------------------------------------------------------------------------------
//  Description:
//    Given a pointer to a mesh area vector, gathers render batches for each of the
//    areas. Order of batches is sorted, based upon distance to camera.
// Arguments:
//   areas - mesharea vector to collect from
//   batches - accumulator for the new batches
//   perObjectData - the per-object data for these batches
//   mesh - mesh containing the geometry to be rendered
//   worldTransform - world transform of the object the areas/mesh belong to
// ---------------------------------------------------------------------------------------
void GetSortedBatchesFromMeshAreaVector( const Tr2MeshAreaVector* areas,
										 ITriRenderBatchAccumulator* batches,
										 const Tr2PerObjectData* perObjectData,
										 const Tr2MeshBase* mesh,
										 float screenSize,
										 const Matrix* worldTransform );

void UpdateRtPerObjectData( const EveSpaceObjectPSData& psData, const Matrix* instanceTransform, Tr2PrimaryRenderContext& renderContext, Tr2ConstantBufferAL& perObjectData );
void UpdateRtVertexBufferData( Tr2PrimaryRenderContext& renderContext, Tr2MeshBasePtr mesh, std::vector<Tr2ConstantBufferAL>& vertexBufferDatas, TriBatchType areaType );

// --------------------------------------------------------------------------------
// Description:
//   EveSpaceObject2 is a base class for objects in space in Eve - namely stations and ships.
//   EveSpaceObject2s can have attachments bound to locators. The locators can either be
//   transforms stored in the 'locators' array, or they can be joints in the skeleton (if
//   it has any). Note that the locator transforms are expected to be static and are not
//   updated per frame, for performance reasons.
// --------------------------------------------------------------------------------
BLUE_CLASS( EveSpaceObject2 ) :
	public IInitialize,
	public ITr2Renderable,
	public IEveSpaceObject2,
	public IEveShadowCaster,
	public IBlueAsyncResNotifyTarget,
	public ITr2Pickable,
	public ITr2BoundingBox,
	public ITriTargetable,
	public IWorldPosition,
	public ITr2ShLightingReceiver,
	public INotify,
	public ITr2SecondaryLightSource,
	public ITr2ImpostorSource,
	public ITr2DebugRenderable,
	public IListNotify,
	public ITr2CurveSetOwner,
	public IEveEffectChildrenOwner,
	public IShaderConfigurer,
	public ITr2SoundEmitterOwner,
	public ITr2ControllerOwner,
	public ITr2GrannyAnimationOwner,
	public IEveInheritPropertiesOwner,
	public IEveSpaceObjectDecalOwner,
	public IEveSpaceObjectAttachmentOwner,
	public ITr2LightOwner,
	public EveEntity,
	public IEveAudioOccluderOwner
{
public:
	EXPOSE_TO_BLUE();

	using IInitialize::Lock;
	using IInitialize::Unlock;

	EveSpaceObject2( IRoot* lockobj = NULL );
	~EveSpaceObject2();

	// locator types (static, bone, etc.)
	enum LocatorType
	{
		ELT_TRANSFORM,
		ELT_JOINT,

		ELT_COUNT,
	};

	// Mesh accessors, used by the builder
	Tr2MeshBase* GetMesh() const
	{
		return m_mesh;
	}
	void SetMesh( Tr2MeshBase* mesh );

	void PlayAnimation( const char* animName, bool replace, int loopCount, float start, float speed, Be::OptionalWithDefaultValue<bool, true> clearWhenDone );
	void PlayAnimationOnce( const char* animName );
	void PlayAnimationEx( const char* animName, int loopCount, float start, float speed, Be::OptionalWithDefaultValue<bool, true> clearWhenDone );
	void ChainAnimation( const char* animName );
	void ChainAnimationEx( const char* animName, int loopCount, float start, float speed );
	void EndAnimation();
	void ClearAnimations();

	// query for the number of bones in the gr2
	int GetBoneCount() const;

	// Actually submit renderables to the list, called from GetRenderables
	virtual void PushRenderables( std::vector<ITr2Renderable*>& renderables );

	//////////////////////////////////////////////////////////////////////////////////////
	// IEveSpaceObject2
	virtual void UpdateSyncronous( const EveUpdateContext& updateContext );
	virtual void UpdateAsyncronous( const EveUpdateContext& updateContext );
	virtual void UpdateVisibility( const EveUpdateContext& updateContext, const Matrix& parentTransform );
	virtual void PrepareShaderData( const EveUpdateContext& updateContext );
	virtual void GetRenderables( std::vector<ITr2Renderable*>& renderables, Tr2ImpostorManager* impostors );
	virtual bool GetBoundingSphere( Vector4& sphere, BoundingSphereQuery query = EVE_BOUNDS_NORMAL ) const;
	virtual void UpdateModelCenterWorldPosition( Vector3& position, Be::Time t );
	virtual void GetModelCenterWorldPosition( Vector3& position ) const;
	virtual bool GetLocalBoundingBox( Vector3& min, Vector3& max );
	virtual void GetLocalToWorldTransform( Matrix& transform ) const;
	virtual void RegisterWithQuadRenderer( Tr2QuadRenderer& quadRenderer );
	virtual void AddQuadsToQuadRenderer( const TriFrustum& frustum, Tr2QuadRenderer& quadRenderer );
	virtual void SetProceduralContainerVariable( const char* name, float value ) override;
	virtual bool IsPickable() const;
	virtual void GetParentData( IEveSpaceObject2::ParentData* pd ) const;
	void InvalidateMergedLocators( LocatorInvalidationReason reason ) override;

	void EnsureChildLocatorMerged() const;
	void UpdateDamageLocatorFilter();
	EveDamageOverlayPtr EnsureChildDamageOverlay( const LocatorSourceRange& range );
	void CollectPartDamageOverlays( std::vector<std::pair<EveDamageOverlay*, int32_t>>& out );

	//////////////////////////////////////////////////////////////////////////////////////
	// IEveShadowCaster
	virtual bool IsCastingShadow( const TriFrustum& cameraFrustum, const IEveShadowFrustum& shadowFrustum, Tr2RenderReason renderReason, float& sizeInShadow ) const override;
	virtual void GetShadowBatches( ITriRenderBatchAccumulator* batches, const Tr2PerObjectData* perObjectData, float shadowPixelSize ) override;
	virtual Tr2PerObjectData* GetShadowPerObjectData( ITriRenderBatchAccumulator* accumulator ) override;
	void PushRtGeometry( Tr2RaytracingManager& rtManager ) const override;

	//////////////////////////////////////////////////////////////////////////////////////
	// IInitialize
	bool Initialize();

	//////////////////////////////////////////////////////////////////////////////////////
	// IListNotify
	virtual void OnListModified( long event, ssize_t key, ssize_t key2, IRoot* value, const IList* list );

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2Renderable
	virtual bool HasTransparentBatches();
	virtual void GetBatches( ITriRenderBatchAccumulator* batches, TriBatchType batchType, const Tr2PerObjectData* perObjectData, Tr2RenderReason reason = TR2RENDERREASON_NORMAL );
	virtual float GetSortValue();
	virtual Tr2PerObjectData* GetPerObjectData( ITriRenderBatchAccumulator* accumulator );
	bool SupportsParallelPerObjectData() const override
	{
		return true;
	}
	virtual bool IsVisible( const EveUpdateContext& updateContext ) const override;

	/////////////////////////////////////////////////////////////////////////////////////
	// IAsyncLoadedResNotifyTarget
	virtual void ReleaseCachedData( BlueAsyncRes* p );
	virtual void RebuildCachedData( BlueAsyncRes* p );

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2Pickable
	virtual IRoot* GetID( uint16_t );
	virtual void GetPickingBatches( ITriRenderBatchAccumulator* batches, Tr2PickTypes pickTypes, const Tr2PerObjectData* perObjectData );

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2BoundingBox
	virtual bool GetOrientedBoundingBox( Vector3& localMin, Vector3& localMax, Matrix& localToWorld ) const;
	virtual bool IsBoundingBoxReady() const;

	/////////////////////////////////////////////////////////////////////////////////////
	// ITriTargetable
	unsigned int GetDamageLocatorCount() const;
	int GetClosestDamageLocatorIndex( const Vector3* position );
	virtual bool GetDamageLocatorPosition( Vector3* out, int index, bool inWorldSpace );
	bool GetDamageLocatorBindPosition( int index, Vector3& out ) const;
	virtual bool GetDamageLocatorDirection( Vector3* out, int index, bool inWorldSpace );
	void GetMissPosition( const Vector3* hit, const Vector3* source, Vector3* out );
	int GetGoodDamageLocatorIndex( const Vector3& position );
	float GetRadius() const;
	int CreateImpact( int damageLocatorIndex, const Vector3& direction, float lifeTime, float size );
	int CreateImpactFromPosition( const Vector3& position, const Vector3& direction, float lifeTime, float size );
	void SetLastDamageLocatorHit( unsigned int locator );

	bool UpdateImpact( Vector3& out, const Vector3& direction, int impactIndex );
	ImpactConfiguration GetImpactConfiguration() const override;
	bool GetImpactPosition( Vector3& out, int locator, const Vector3& posPrev, const Vector3& posNow, float epsilon );
	bool HasImpactConfigurationShield() const;

	/////////////////////////////////////////////////////////////////////////////////////
	// IWorldPosition
	virtual Vector3 GetWorldPosition();
	virtual Quaternion GetWorldRotation();


	/////////////////////////////////////////////////////////////////////////////////////
	// INotify
	bool OnModified( Be::Var* value );

	//////////////////////////////////////////////////////////////////////////////////////
	// EveEntity
	void RegisterComponents() override;
	void UnRegisterComponents() override;

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2ShLightingReceiver
	virtual void UpdateShLighting( Tr2ShLightingManager&, const EveUpdateContext& updateContext );
	virtual void ClearShLighting();

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2SecondaryLightSource
	void RegisterSecondaryLightSource( Tr2ShLightingManager& manager );
	void UnregisterSecondaryLightSource( Tr2ShLightingManager& manager );

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2ImpostorSource
	virtual void GetImpostorBatches( const TriFrustum& frustum, std::map<TriBatchType, ITriRenderBatchAccumulator*>& batches );
	virtual float GetRenderPriority( const ImpostorHash& oldHash, const ImpostorHash& newHash ) const;
	virtual bool GetImpostorBoundingSphere( Vector4& sphere ) const;
	virtual void GetLastImpostorBoundingSphere( Vector4& sphere ) const;


	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2DebugRenderable
	virtual void GetDebugOptions( Tr2DebugRendererOptions& options );
	virtual void RenderDebugInfo( ITr2DebugRenderer2& renderer );

	/////////////////////////////////////////////////////////////////////////////////////
	// IEveEffectChildrenOwner
	EveSpaceObjectChildPtr GetEffectChildByName( const char* name ) const;
	void AddToEffectChildrenList( EveSpaceObjectChild* child );
	void RemoveFromEffectChildrenList( EveSpaceObjectChild* child );
	PEveSpaceObjectChildVector& GetEffectChildren()
	{
		return m_effectChildren;
	}

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2ControllerOwner
	void SetControllerVariable( const char* name, float value );
	void HandleControllerEvent( const char* name ) override;
	void StartControllers();
	bool GetControllerValueByName( const char* name, float& out );
	virtual void AddController( ITr2Controller* controller ) override;

	/////////////////////////////////////////////////////////////////////////////////////
	// IEveSpaceObjectDecalOwner
	virtual void AddDecal( EveSpaceObjectDecalPtr newDecal ) override;

	/////////////////////////////////////////////////////////////////////////////////////
	// IEveSpaceObjectAttachmentOwner
	virtual void AddAttachment( IEveSpaceObjectAttachment* attachment ) override;
	virtual void ClearAttachments() override;

	/////////////////////////////////////////////////////////////////////////////////////
	// ITr2LightOwner
	virtual void GetLights( Tr2LightManager& lightManager ) const override;
	virtual void AddLight( Tr2Light* newLight );
	virtual void ClearLights();

	// For stateful GPU particles
	ITriVectorFunctionPtr GetPositionFunction();

	Vector3 GetModelWorldPosition() const;
	void GetWorldVelocity( Vector3& velocity ) const;

	Tr2GrannyAnimation* GetAnimationController() const override
	{
		return m_animationUpdater;
	}
	bool IsAnimated() const;

	// bounding sphere
	void SetBoundingSphereInformation( const CcpMath::Sphere& boundingSphere );
	Be::Result<std::string> GetLocalBoundingBoxFromScript( std::pair<Vector3, Vector3>& result );
	void GetShapeEllipsoid( Vector3& center, Vector3& radius );
	void SetShapeEllipsoid( const CcpMath::AxisAlignedEllipsoid& ellipsoid );

	// access to visiblity
	float GetEstimatedPixelDiameter() const;
	bool IsInFrustum() const;
	bool IsImpostor() const;

	// access curve sets
	void UpdateCurveSet( const std::string& name, Be::Time time );
	void PlayCurveSet( const std::string& name, const std::string& rangeName );
	void StopCurveSet( const std::string& name );
	float GetCurveSetDuration( const std::string& name ) const;
	float GetRangeDuration( const std::string& name, const std::string& rangeName ) const;

	// access stuff
	void AddCurveSet( TriCurveSetPtr newCurveSet );
	void AddLocator( EveLocator2* newLocator );
	void AddOverlayEffect( EveMeshOverlayEffectPtr newOverlayEffect );
	void RemoveOverlayEffect( EveMeshOverlayEffectPtr newOverlayEffect );
	EveMeshOverlayEffectPtr GetOverlayEffectByName( const char* name ) const;
	const PEveMeshOverlayEffectVector& GetOverlayEffects() const
	{
		return m_overlayEffects;
	}
	void AddLocatorSet( const char* name, const Locator* locators, size_t locatorCount );
	Vector3 GetDamageLocator( uint32_t index ) const;
	Vector3 GetDamageLocatorDirectionLocal( uint32_t index ) const;
	const LocatorStructureList* GetLocatorsForSet( const BlueSharedString& setName ) const;
	void MergeToLocatorSet( const EveLocatorSets& locatorSet );
	void RunDamageLocatorFilter();

	PEveLocatorSetsVector& GetLocatorSets()
	{
		return m_locatorSets;
	}

	// clear stuff
	void ClearLocatorSets();

	void AddCustomMask( EveCustomMaskPtr newCustomMask );

	// access to children
	void AddToChildrenList( EveTransformPtr transform );

	void AddObserver( TriObserverLocalPtr observer ) override;

	// Generic locator functions
	int GetClosestLocatorIndex( const Vector3* position, BlueSharedString locatorSetName );
	unsigned int GetLocatorCount( BlueSharedString locatorSetName ) const;
	Vector3 GetLocatorPositionFromSet( int index, bool inWorldSpace, BlueSharedString locatorSetName );

	/**
	 * @brief The point on an edge of the object's own geometry (its mesh, or a modular object's
	 * parts) nearest to position, and the normal to project a decal along so it wraps the edge.
	 * @see DecalTriangleCache::FindNearestEdge
	 * @param position, radius Object space; only edges within radius are considered.
	 * @return (found, (position, normal)) in object space. Not found while a mesh's triangle
	 *   cache is still being built, which the first call on that mesh starts.
	 */
	std::pair<bool, std::pair<Vector3, Vector3>> GetNearestHullEdge( const Vector3& position, float radius );

	/**
	 * @brief The point on the object's own geometry (its mesh, or a modular object's parts) nearest
	 * to position, and that surface's normal, turned towards position.
	 * @see DecalTriangleCache::FindNearestSurface
	 * @param position, radius Object space; only surfaces within radius are considered.
	 * @return (found, (position, normal)) in object space. Not found while a mesh's triangle
	 *   cache is still being built, which the first call on that mesh starts.
	 */
	std::pair<bool, std::pair<Vector3, Vector3>> GetNearestSurfacePoint( const Vector3& position, float radius );

	// Status of QueryNearestHullEdge and QueryNearestSurfacePoint
	enum class GeometryQueryStatus : int
	{
		FOUND = 0,
		// nothing within the radius, and every part in reach was searched
		NONE = 1,
		// nothing found yet: a part in reach is still building its triangle cache, ask again later
		PENDING = 2,
	};

	/**
	 * @brief GetNearestHullEdge, telling a part still building its triangle cache from nothing in reach.
	 * @return (status, (position, normal)), status a GeometryQueryStatus.
	 */
	std::pair<int, std::pair<Vector3, Vector3>> QueryNearestHullEdge( const Vector3& position, float radius );

	/**
	 * @brief GetNearestSurfacePoint, telling a part still building its triangle cache from nothing in reach.
	 * @return (status, (position, normal)), status a GeometryQueryStatus.
	 */
	std::pair<int, std::pair<Vector3, Vector3>> QueryNearestSurfacePoint( const Vector3& position, float radius );

private:
	// The nearest of query( cache, part-space point, part-space radius ) over the object's own geometry
	template<typename Query>
	std::pair<GeometryQueryStatus, std::pair<Vector3, Vector3>> FindNearestOnGeometry( const Vector3& position, float radius, Query&& query );

public:
	Vector3 GetLocatorRotationFromSet( int index, bool inWorldSpace, BlueSharedString locatorSetName );
	bool GetLocatorPosition( Vector3* out, int index, bool inWorldSpace, BlueSharedString locatorSetName );
	bool GetLocatorDirection( Vector3* out, int index, bool inWorldSpace, BlueSharedString locatorSetName );
	int GetGoodLocatorIndex( const Vector3& position, BlueSharedString locatorSetName );
	// Function to find closest locator without worrying about direction of locator
	int GetCloseLocatorIndex( const Vector3& position, BlueSharedString locatorSetName );

	// access to curves
	void SetModelRotationCurve( ITriQuaternionFunctionPtr rotationCurve );
	void SetModelTranslationCurve( ITriVectorFunctionPtr translationCurve );
	ITriQuaternionFunctionPtr GetModelRotationCurve() const
	{
		return m_modelRotation;
	};
	ITriVectorFunctionPtr GetModelTranslationCurve() const
	{
		return m_modelTranslation;
	};

	// access to dna
	void SetDnaString( const char* dna );

	// access to impacts
	void SetImpactOverlay( EveImpactOverlayPtr overlay );
	EveImpactOverlayPtr GetImpactOverlay() const;
	void SetImpactDamageState( float shield, float armor, float hull, bool doCreateArmorImpacts );
	void SetImpactAnimation( const std::string& name, bool enable, float duration );
	void ClearImpactDamage();

	int GetLastDamageLocatorHit();

	// dynamic bounding sphere
	void EnableDynamicBoundingSphere( bool enable );

	uint32_t GetPerObjectDataSize( Tr2RenderContextEnum::ShaderType shaderType ) const;
	void UpdatePerObjectBuffer( Tr2RenderContextEnum::ShaderType shaderType, uint32_t size, void* );

	void GetPerObjectStructs( EveSpaceObjectVSData& vsData, EveSpaceObjectPSData& psData ) const;

	// external parameters
	void AddExternalParameter( Tr2ExternalParameter* externalParameter );

	std::map<std::string, float> GetControllerVariables() const;

	void SetShaderOption( const BlueSharedString& name, const BlueSharedString& value ) override;

	ITr2AudEmitterPtr FindSoundEmitter( const char* name ) override;

	/////////////////////////////////////////////////////////////////////////////////////
	// clip sphere modification
	void ResetClipSphereCenter();
	void ResetClipSphereCenterToPos( Vector3 center );

	Matrix GetEveLocatorTransform( const char* name ) const;

	void SetReflectionMode( EntityComponents::ReflectionMode mode );
	void SetIsAnimated( bool isAnimated );
	void SetCastsShadow( bool castShadow );

	int GetLastUsedMeshLod() const;

	void SetInheritProperties( const Color* colorSet ) override;

	void SetMute( bool isMute );

	float GetBoundingSphereRadius() const;
	Vector3 GetBoundingSphereCenter() const;

protected:
	// Activation-Strength
	float m_activationStrength;

	float m_maxSpeed;

	// LODing
	void FreezeHighDetailMesh();
	virtual void EstimatePixelDiameter( const TriFrustum& frustum );
	virtual void UpdateWorldBounds();

	// damage locators
	Vector3 GetTransformedDamageLocator( uint32_t index );

	void PrepareForAnimation();
	void GetBatchesFromOverlayVector( ITriRenderBatchAccumulator* batches, const Tr2PerObjectData* perObjectData, TriBatchType batchType, Tr2MeshBase* mesh );

	// Consideration for child classes
	void PushChildrenAndDecalRenderables( std::vector<ITr2Renderable*>& renderables );

	virtual void UpdateWorldTransform( Be::Time time );

	std::string m_name;
	std::string m_dna;

	bool m_update;
	bool m_display;
	bool m_mute;
	bool m_allowLodSelection;
	bool m_isPickable;
	bool m_isAnimated;
	bool m_castShadow;
	std::vector<TriRenderBatchAreaBlocksWithSharedMaterial> m_shadowMeshOpaqueAreas;

	Matrix m_worldTransform;
	Matrix m_invWorldTransform;
	Vector3 m_worldPosition; // used to expose the position of the object to python
	Vector3 m_worldVelocity;
	Quaternion m_worldRotation;
	float m_modelScale;

	Tr2MeshBasePtr m_mesh;

	/////////////////////////////////////////////////////////////////////////////////////
	// per-object data
	Tr2PersistentPerObjectData<EveSpaceObject2> m_perObjectDataVs;
	Tr2PersistentPerObjectData<EveSpaceObject2> m_perObjectDataPs;
	Vector4 m_spaceObjectShipData;
	EveSpaceObjectPSData m_psData;
	EveSpaceObjectVSData m_vsData;

	/////////////////////////////////////////////////////////////////////////////////////
	// lod level
	Tr2Lod m_lodLevel;
	Tr2Lod m_lodLevelWithChildren;

	TriGeometryResPtr m_geometryResFromMesh;

	/////////////////////////////////////////////////////////////////////////////////////
	// dissolve
	float m_clipSphereFactor;
	float m_oldClipSphereFactor;
	float m_clipSphereFactor2;
	float m_oldClipSphereFactor2;
	Vector3 m_clipSphereCenter;

	bool m_impostorMode;
	// Set to true if the object is inside the frustum
	bool m_isInFrustum;
	bool m_isInFrustumInShadow;

	// Set to true if the object is inside the frustum and its estimated
	// pixel diameter is above the visibility threshold
	bool m_isVisible;
	bool m_isMeshVisible;

	// Estimated pixel diameter, based on bounding sphere of the geometry. Only
	// valid if we're inside the frustum.
	float m_estimatedPixelDiameter;
	float m_estimatedPixelDiameterWithChildren;
	float m_meshScreenSize;


	Tr2GrannyAnimationPtr m_animationUpdater;

	/////////////////////////////////////////////////////////////////////////////////////
	// bounding sphere info
	Vector3 m_boundingSphereCenter;
	float m_boundingSphereRadius;

	Vector3 m_boundingSphereWorldCenter;
	float m_boundingSphereWorldRadius;
	Vector4 m_dynamicBoundingSphere;

	bool m_allAreasCastShadow;
	void CacheAllAreasCastShadow();

	Vector4 CalculateSkinnedBoundingSphere();
	std::pair<Vector3, Vector3> CalculateSkinnedBoundingBoxFromTransform( const Matrix& transform );

	bool RebuildBoundingSphereInformation();

	/////////////////////////////////////////////////////////////////////////////////////
	// bounding box info
	Vector3 m_localAabbMin;
	Vector3 m_localAabbMax;

	/////////////////////////////////////////////////////////////////////////////////////
	// shape ellipsoid info
	Vector3 m_shapeEllipsoidCenter;
	Vector3 m_shapeEllipsoidRadius;
	Vector3 m_generatedShapeEllipsoidCenter;
	Vector3 m_generatedShapeEllipsoidRadius;

	/////////////////////////////////////////////////////////////////////////////////////
	// overlay effects
	std::vector<TriRenderBatchAreaBlock> m_overlayMeshAreaBlocks[EveMeshOverlayEffect::TYPE_COUNT];
	PEveMeshOverlayEffectVector m_overlayEffects;

	/////////////////////////////////////////////////////////////////////////////////////
	// decals
	PEveSpaceObjectDecalVector m_decals;

	/////////////////////////////////////////////////////////////////////////////////////
	// Locators
	PEveLocator2Vector m_locators;
	const Matrix* GetLocatorTransform( LocatorType lt, unsigned int lix );
	LocatorType DetermineLocatorType( const char* locatorName, unsigned int& locatorIndex ) const;
	bool FindLocatorTransformByName( const char* name, unsigned int& ix ) const;
	bool FindLocatorJointByName( const char* name, unsigned int& ix ) const;
	unsigned int CountLocatorsByPrefix( const char* namePrefix ) const;

	/////////////////////////////////////////////////////////////////////////////////////
	// Damage
	EveImpactOverlayPtr m_impactOverlay;
	int m_lastDamageLocatorHit;

	/////////////////////////////////////////////////////////////////////////////////////
	// PlacementObservers
	PTriObserverLocalVector m_observers;

	// It would be really, really nice not to have to hold on to the ball twice
	// but we can't do it without writing another interface, or linking to destiny
	ITriVectorFunctionPtr m_ballPosition;
	ITriQuaternionFunctionPtr m_ballRotation;
	ITriQuaternionFunctionPtr m_modelRotation;
	ITriVectorFunctionPtr m_modelTranslation;

	/////////////////////////////////////////////////////////////////////////////////////
	// locator sets
	PEveLocatorSetsVector m_locatorSets;

	/////////////////////////////////////////////////////////////////////////////////////
	// Dynamic lighting
	PTr2LightVector m_lights;


	Color m_albedoColor;
	float m_secondaryLightingSphereRadius;

	PIEveSpaceObjectAttachmentVector m_attachments;

	/////////////////////////////////////////////////////////////////////////////////////
	// children
	PIEveTransformVector m_children;
	virtual bool DisplayChildren() const;

	/////////////////////////////////////////////////////////////////////////////////////
	// Effect children
	PEveSpaceObjectChildVector m_effectChildren;
	EveChildInheritPropertiesPtr m_inheritProperties;

	/////////////////////////////////////////////////////////////////////////////////////
	// custom masks
	PEveCustomMaskVector m_customMasks;

	/////////////////////////////////////////////////////////////////////////////////////
	// dirt levels
	float m_dirtLevel;

	Be::Time m_lastCurveUpdateTime;
	Be::Time m_lastUpdateTransformTime;
	// Children transforms

	Vector3d m_previousPosition;
	Tr2BindingVector3Ptr m_positionDelta;
	PTriCurveSetVector m_curveSets;

	/////////////////////////////////////////////////////////////////////////////////////
	// Object space damage locator information
	// Pass the locator's index in the merged damage locator set as mergedDamageIndex so that
	// locators owned by a child part get the child's bone pose applied; -1 for other sets.
	virtual void GetLocatorInObjectSpace( Vector3& position, Vector3& direction, const Locator& locator, int mergedDamageIndex = -1 ) const;


	/////////////////////////////////////////////////////////////////////////////////////
	// Observer position
	virtual Matrix GetObserverTransform();

	ITr2AudGeometryPtr m_audioGeometry;
	EveAudioOccluder m_audioOccluder;
	bool m_isAudioOccluder = true;
	/// True when UpdateSyncronous ran since the last UpdateAudioGeometry.
	bool m_audioGeometryRequested;

	ITr2AudGeometryPtr GetAudioGeometry() const;

public:
	virtual bool IsAudioOccluder() const override
	{
		return m_isAudioOccluder;
	}

	/////////////////////////////////////////////////////////////////////////////////////
	// IEveAudioOccluderOwner
	void UpdateAudioGeometry() override;

protected:
	void SetAudioGeometry( ITr2AudGeometry* audioGeometry );
	void UnregisterAudioGeometry();

private:
#if BLUE_WITH_PYTHON
	static PyObject* PyTransformLocators( PyObject* self, PyObject* args );
	static PyObject* PyGetTransformedLocatorsFromSet( PyObject* self, PyObject* args );
#endif

	void ReleaseDamageFilterSessions();
	bool CollectOccluders();
	bool AreOccludersReadyForRaycasts();
	void RefreshDamageLocatorMask( const LocatorStructureList* damageLocators );

	bool m_dynamicBoundingSphereEnabled;

	PTr2ExternalParameterVector m_externalParameters;

	PITr2ControllerVector m_controllers;
	std::vector<std::pair<std::string, float>> m_controllerVariables;

	EntityComponents::ReflectionMode m_reflectionMode;

	void UpdateRtMesh( const EveUpdateContext& updateContext );
	void UpdateRtSkeleton();
	mutable Tr2ConstantBufferAL m_rtPerObjectData;

	Tr2RingBufferOffsets m_boneOffsets;

	mutable std::vector<LocatorSourceRange> m_mergedDamageLocatorSources; // Ranges identifying damage locators owners in m_mergedLocatorSets.
	mutable std::vector<EveLocatorSetsPtr> m_mergedLocatorSets; // Locator sets of this object and all children.
	std::vector<bool> m_damageLocatorEnabled; // Mask for damage locators in m_mergedLocatorSets to filter selection.
	mutable bool m_mergedLocatorSetsDirty; // Does m_mergedLocatorSets need to be rebuilt?
	bool m_damageLocatorAutoFilterEnabled; // For debugging purposes: Shall we run damage locator filtering whenever parts are moved?
	bool m_damageLocatorFilterRequested; // Did someone request filtering damage locator?
	std::vector<DamageFilterOccluder> m_damageFilterOccluders; // Occluders used during damage locator filtering (geometry to raycast against).
	std::vector<EveChildGeometryArea> m_damageFilterAreas; // Areas referenced by m_damageFilterOccluders.
	enum class DamageFilterState // State machine for damage locator filtering, since we have to wait on stuff before we can start raycasting.
	{
		Idle, // No need to run filtering this frame.
		Pending, // Filtering has been requested. We need to collect occluders and wait until their geometry IsPrepared.
		SessionActive // Occluders have been collected. We need to wait until the BVH is ready, and then we can start raycasting.
	} m_damageFilterState;
};

TYPEDEF_BLUECLASS( EveSpaceObject2 );

#endif // EveSpaceObject2_H
