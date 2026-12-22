// Copyright © 2026 CCP ehf.

#pragma once

#include "../ITr2TextureProvider.h"
#include "Tr2VoxelData.h"
#include "Utilities/SignedDistanceField.h"
#include "../Tr2DeviceResource.h"

/**
* @brief Texture that stores signed distance field data.
*/
class Tr2SdfVoxelTexture : public ITr2TextureProvider, public INotify, public IInitialize, public Tr2DeviceResource
{
public:
	EXPOSE_TO_BLUE();

	Tr2SdfVoxelTexture( IRoot* lockobj = nullptr );
	~Tr2SdfVoxelTexture();

	/**
	 * @brief Defines storage formats for SDF texture data.
	 */
	enum class StorageFormat
	{
		Int8Norm,
		Int16Norm,
		Float16,
		Float32,
	};

	bool Initialize() override;
	bool OnModified( Be::Var* value ) override;

	/**
	*	@brief Gets the texture.
	*/
	Tr2TextureAL* GetTexture() override;

	/**
	*	@brief Gets the texture change event.
	*/
	OnTextureChangeEvent& OnTextureChange() override;

	void SetVoxelData( Tr2VoxelData* voxelData );
	IRootPtr GetVoxelData() const;

	int32_t GetShapeChannelIndex() const;
	void SetShapeChannelIndex( int32_t channelIndex );

	float GetShapeChannelScale() const;
	void SetShapeChannelScale( float scale );

	float GetShapeChannelOffset() const;
	void SetShapeChannelOffset( float offset );

	int32_t GetOccupancyChannelIndex() const;
	void SetOccupancyChannelIndex( int32_t channelIndex );

	StorageFormat GetStorageFormat() const;
	void SetStorageFormat( StorageFormat format );

	float GetOutputScale() const;
	void SetOutputScale( float scale );

	float GetOutputOffset() const;
	void SetOutputOffset( float offset );

	/**
	*	@brief Returns whether the texture is valid.
	*/
	bool IsValid() const;

	/**
	*	@brief Gets the width of the texture.
	*/
	uint32_t GetWidth() const;

	/**
	*	@brief Gets the height of the texture.
	*/
	uint32_t GetHeight() const;

	/**
	*	@brief Gets the depth of the texture.
	*/
	uint32_t GetDepth() const;

	/**
	*	@brief Gets the mip count of the texture.
	*/
	uint32_t GetMipCount() const;

	/**
	*	@brief Gets the format of the texture.
	*/
	Tr2RenderContextEnum::PixelFormat GetFormat() const;

	/**
	*	@brief Gets the type of the texture.
	*/
	Tr2RenderContextEnum::TextureType GetType() const;


	/**
	 * @brief Creates and initializes the object (exposed to Python).
	 * @param voxelData Voxel data source.
	 * @param shapeChannelIndex Channel index for the signed distance field data.
	 * @param shapeChannelScale Scale factor for the signed distance field data (useful for normalized formats).
	 * @param shapeChannelOffset Offset for the signed distance field data (useful for normalized formats).
	 * @param occupancyChannelIndex Channel index for the occupancy data.
	 */
	BlueStdResult Create( Be::Optional<Tr2VoxelData*> voxelData, Be::Optional<int32_t> shapeChannelIndex, Be::Optional<float> shapeChannelScale, Be::Optional<float> shapeChannelOffset, Be::Optional<int32_t> occupancyChannelIndex );

	/**
	 * @brief Pauses rebuilds on property changes until UnlockBuild is called. This is useful when multiple properties are being changed at once, to avoid unnecessary rebuilds.
	 * It is possible to call LockBuild multiple times, but UnlockBuild must be called the same number of times to unlock the build process.
	 */
	void LockBuild();

	/**
	 * @brief Unpauses geometry builds. If a rebuild was pending while locked, it will be triggered now.
	 */
	void UnlockBuild();

private:
	struct SdfBuild;

	void ReleaseResources( TriStorage s ) override;
	bool OnPrepareResources() override;

	static void Build( void* ctx );
	static void Prepare( void* ctx );

	/**
	 * @brief Cancels the current build if one is in progress.
	 */
	void CancelBuild();

	/**
	* @brief Rebuilds the texture from the voxel data. This function is called when the voxel data or the channel is set.
	*/
	void RebuildTexture();

	/**
	*	@brief Called when the voxel data is modified.
	*	@param modifiedChannels The channels that were modified.
	*/
	void OnVoxelDataChanged( Tr2VoxelData::ModifiedChannels modifiedChannels );

	// The texture owned by this class.
	Tr2TextureAL m_texture;

	// The texture change callback event, which is broadcast when the texture is modified.
	OnTextureChangeEvent m_onTextureChange;

	// The voxel data associated with this texture.
	Tr2VoxelDataPtr m_voxelData;

	// The voxel data channel containing SDF to use for the texture.
	int32_t m_shapeChannelIndex = 0;
	// The transform to apply to the SDF data when generating the texture.
	voxelUtils::SignedDistanceField::LinearTransform m_shapeTransform;
	// The voxel data channel containing occupancy to use for the texture.
	int32_t m_occupancyChannelIndex = -1;

	// The storage format to use for the texture.
	StorageFormat m_storageFormat = StorageFormat::Float16;
	// The transform to apply to the output texture data.
	voxelUtils::SignedDistanceField::LinearTransform m_outputTransform;

	// The number of times LockBuild has been called without a matching UnlockBuild.
	int32_t m_buildLock = 0;
	// Whether a rebuild is pending while the build is locked.
	bool m_rebuildPending = false;

	// The current build in progress.
	SdfBuild* m_build = nullptr;
};

TYPEDEF_BLUECLASS( Tr2SdfVoxelTexture );