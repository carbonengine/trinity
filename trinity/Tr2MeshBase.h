// Copyright © 2014 CCP ehf.

#pragma once
#ifndef Tr2MeshBase_h
#define Tr2MeshBase_h

#include "Tr2MeshArea.h"
#include "ITr2Renderable.h"
#include "TriRenderBatch.h"
#include "Tr2DebugRenderer.h"
#include "Utilities/Tr2MaterialBoundsAdjustment.h"

#include "Tr2RingBuffer.h"
#include "Tr2ScreenSizeRequests.h"

BLUE_DECLARE( Tr2GeometryProvider );

struct TriGeometryResSkeletonData;
class ITriRenderBatchAccumulator;
class Tr2PerObjectData;
struct TriGeometryResLodData;
class TriRenderBatch;
class Tr2RaytracingMesh;

BLUE_CLASS( Tr2MeshBase ) :
	public IListNotify
{
public:
	EXPOSE_TO_BLUE();

	Tr2MeshBase( IRoot* lockobj = NULL );
	~Tr2MeshBase();

	virtual void GetBatches( ITriRenderBatchAccumulator* batches,
							 const Tr2MeshAreaVector* areas,
							 const Tr2PerObjectData* data,
							 float screenSize = std::numeric_limits<float>::max(),
							 bool reverseWinding = false ) const;

	Tr2MeshAreaVector* GetAreas( TriBatchType areaType );
	const Tr2MeshAreaVector* GetAreas( TriBatchType areaType ) const;
	void CollectAreaBlocks( std::vector<TriRenderBatchAreaBlock>& areaBlockVector, TriBatchType areaType ) const;
	void CollectAreaBlocksWithSharedMaterials( std::vector<TriRenderBatchAreaBlocksWithSharedMaterial>& collectors, TriBatchType areaType ) const;


	void SetShaderOption( const BlueSharedString& name, const BlueSharedString& value );

	int GetMeshIndex() const
	{
		return m_meshIndex;
	};

	virtual CcpMath::AxisAlignedBox GetBounds( const Matrix* boneTransforms = nullptr, const int32_t* meshBindingIndices = nullptr, size_t boneCount = 0, const Tr2MorphTargetAnimationData* morphTargets = nullptr, size_t morphTargetsCount = 0 ) const;
	virtual CcpMath::AxisAlignedBox GetAreaBounds( unsigned int areaIx, const Matrix* boneTransforms = nullptr ) const;

	bool GetBoundingBox( Vector3& min, Vector3& max ) const;

	bool BindToRig( const std::string* boneList, const int numBones, TriGeometryResSkeletonData* renderRig, bool forceRebind = false );

	virtual bool IsLoading() const = 0;

	const char* GetName() const
	{
		return m_name.c_str();
	}
	const wchar_t* GetGeometryResPath() const;

	bool GetDisplay() const;

	virtual Tr2GeometryProvider* GetGeometryResource() const = 0;

	virtual std::vector<std::string>* GetMorphTargetNames() const;
	virtual bool IsBakedMorph( int index ) const;
	virtual void SetMorphTargetWeight( const char* name, float weight );
	virtual float GetMorphTargetWeight( const char* name );
	virtual std::vector<bool>* GetAllBakedMorphTargetStates() const;
	virtual void SetBakedMorphTarget( const char* name, bool isBaked );
	virtual bool GetBakedMorphTarget( const char* name );
	virtual const std::unordered_map<std::string, Tr2MorphTargetAnimationData>& GetMorphAnimations() const;

	/////////////////////////////////////////////////////////////////////////////////////
	// IListNotify
	/////////////////////////////////////////////////////////////////////////////////////
	void OnListModified(
		long event,
		ssize_t key,
		ssize_t key2,
		IRoot* value,
		const IList* theList );

	virtual void GetDebugOptions( Tr2DebugRendererOptions& options );
	virtual void RenderDebugInfo( const Matrix& worldTransform, ITr2DebugRenderer2& renderer, const Matrix* boneTransforms = nullptr, const int32_t* meshBindingIndices = nullptr, size_t boneCount = 0, const Tr2MorphTargetAnimationData* morphTargets = nullptr, size_t morphTargetsCount = 0 );

	Tr2RaytracingMesh* GetOrCreateRtMesh();
	Tr2RaytracingMesh* GetRtMesh() const;

	std::vector<Tr2MeshAreaPtr> GetAllAreas() const;

	Tr2MaterialBoundsAdjustment GetMaterialBoundsAdjustment() const;
	void SetMaterialBoundsAdjustment( const Tr2MaterialBoundsAdjustment& adjustment );

	void UseWithScreenSize( float screenSize, float worldRadius ) const;

	int GetAreasCount() const;

protected:
	unsigned int FindJoint( const std::string* boneList, const int numBones, const char* name ) const;
	void CacheBounds();

protected:
	std::string m_name;
	bool m_display;
	int32_t m_meshIndex;

	PTr2MeshAreaVector m_opaqueAreas;
	PTr2MeshAreaVector m_decalAreas;
	PTr2MeshAreaVector m_depthAreas;
	PTr2MeshAreaVector m_transparentAreas;
	PTr2MeshAreaVector m_additiveAreas;
	PTr2MeshAreaVector m_pickableAreas;
	PTr2MeshAreaVector m_mirrorAreas;
	PTr2MeshAreaVector m_decalNormalAreas;
	PTr2MeshAreaVector m_depthNormalAreas;
	PTr2MeshAreaVector m_opaquePrepassAreas;
	PTr2MeshAreaVector m_decalPrepassAreas;
	PTr2MeshAreaVector m_geometryEraserAreas;
	PTr2MeshAreaVector m_flareAreas;
	PTr2MeshAreaVector m_distortionAreas;

	PTr2MeshAreaVector* m_areaLookupArray[TRIBATCHTYPE_COUNT_OF_BATCH_TYPES];

	struct ScreenSizeCache
	{
		const Tr2GeometryProvider* geometry = nullptr;
		const TriGeometryResLodData* lod = nullptr;
		float worldRadius = 0.0f;
		uint32_t generation = 0;
		Tr2ScreenSizeRequests requests;
		std::atomic<bool> busy{ false };
	};
	mutable ScreenSizeCache m_screenSizeCache;

	// skeleton/bone data
	std::vector<unsigned int> m_jointMappingAnimRig;
	const std::string* m_pBoneList;
	int m_numBones;
	TriGeometryResSkeletonData* m_renderRig;

	bool m_forcedRebind;

	CcpMath::AxisAlignedBox m_cachedBounds;
	Tr2MaterialBoundsAdjustment m_boundsAdjustment;

	std::unique_ptr<Tr2RaytracingMesh> m_rtMesh;
};

TYPEDEF_BLUECLASS( Tr2MeshBase );
BLUE_DECLARE_VECTOR( Tr2MeshBase );


Tr2RenderBatch CreateGeometryBatch( TriGeometryResLodData* lod, Tr2MeshArea* area, const Tr2PerObjectData* data, bool reverseWinding = false );


#endif // Tr2MeshBase_h