// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2SdfVoxelTexture.h"

namespace
{
Be::VarChooser Tr2SdfVoxelTextureStorageFormatChooser[] = {
	{ "Int8Norm", BeCast( Tr2SdfVoxelTexture::StorageFormat::Int8Norm ), "Normalized 8-bit integer" },
	{ "Int16Norm", BeCast( Tr2SdfVoxelTexture::StorageFormat::Int16Norm ), "Normalized 16-bit integer" },
	{ "Float16", BeCast( Tr2SdfVoxelTexture::StorageFormat::Float16 ), "16-bit floating point" },
	{ "Float32", BeCast( Tr2SdfVoxelTexture::StorageFormat::Float32 ), "32-bit floating point" },
	{ 0 }
};
}

BLUE_REGISTER_ENUM_EX(
	"Tr2SdfVoxelTextureStorageFormat",
	Tr2SdfVoxelTexture::StorageFormat,
	Tr2SdfVoxelTextureStorageFormatChooser,
	ENUM_REG_ENUM_OBJECT_ON_MODULE );


BLUE_DEFINE( Tr2SdfVoxelTexture );

const Be::ClassInfo* Tr2SdfVoxelTexture::ExposeToBlue()
{
	EXPOSURE_BEGIN( Tr2SdfVoxelTexture, "Texture composed from voxel data" )
		MAP_INTERFACE( IInitialize )
		MAP_INTERFACE( INotify )
		MAP_INTERFACE( ITr2TextureProvider )

		MAP_ATTRIBUTE( "voxelData", m_voxelData, "The voxel data associated with this texture", Be::PERSISTONLY )
		MAP_PROPERTY( "voxelData", GetVoxelData, SetVoxelData, "The voxel data associated with this texture\n\n:jessica-group: Input" )

		MAP_ATTRIBUTE( "shapeChannelIndex", m_shapeChannelIndex, "", Be::PERSISTONLY )
		MAP_PROPERTY( "shapeChannelIndex", GetShapeChannelIndex, SetShapeChannelIndex, "Index of the shape channel in the voxel data\n\n:jessica-group: Input" )

		MAP_ATTRIBUTE( "shapeTransformScale", m_shapeTransform.scale, "", Be::PERSISTONLY )
		MAP_PROPERTY( "shapeTransformScale", GetShapeChannelScale, SetShapeChannelScale, "Shape channel data transform linear scale (useful for normalized data)\n\n:jessica-group: Input" )
		MAP_ATTRIBUTE( "shapeTransformOffset", m_shapeTransform.offset, "", Be::PERSISTONLY )
		MAP_PROPERTY( "shapeTransformOffset", GetShapeChannelOffset, SetShapeChannelOffset, "Shape channel data transform linear offset (useful for normalized data)\n\n:jessica-group: Input" )

		MAP_ATTRIBUTE( "occupancyChannelIndex", m_occupancyChannelIndex, "", Be::PERSISTONLY )
		MAP_PROPERTY( "occupancyChannelIndex", GetOccupancyChannelIndex, SetOccupancyChannelIndex, "Index of the occupancy channel in the voxel data\n\n:jessica-group: Input" )

		MAP_ATTRIBUTE_WITH_CHOOSER( "storageFormat", m_storageFormat, "Storage format used to create the texture (see trinity.Tr2SdfVoxelTextureStorageFormat)\n\n:jessica-group: Output", Be::READWRITE | Be::NOTIFY | Be::PERSIST | Be::ENUM, Tr2SdfVoxelTextureStorageFormatChooser )

		MAP_ATTRIBUTE( "outputTransformScale", m_outputTransform.scale, "", Be::PERSISTONLY )
		MAP_PROPERTY( "outputTransformScale", GetOutputScale, SetOutputScale, "Output transform linear scale (useful for normalized data)\n\n:jessica-group: Output" )
		MAP_ATTRIBUTE( "outputTransformOffset", m_outputTransform.offset, "", Be::PERSISTONLY )
		MAP_PROPERTY( "outputTransformOffset", GetOutputOffset, SetOutputOffset, "Output transform linear offset (useful for normalized data)\n\n:jessica-group: Output" )

		MAP_PROPERTY_READONLY( "width", GetWidth, "The width of the texture" );
		MAP_PROPERTY_READONLY( "height", GetHeight, "The height of the texture" );
		MAP_PROPERTY_READONLY( "depth", GetDepth, "The depth of the texture" );
		MAP_PROPERTY_READONLY( "mipCount", GetMipCount, "The number of mip levels of the texture" );
		MAP_PROPERTY_READONLY( "format", GetFormat, "The pixel format of the texture" );
		MAP_PROPERTY_READONLY( "type", GetType, "The type of the texture" );
		MAP_PROPERTY_READONLY( "valid", IsValid, "Whether the texture generated from the voxel data is valid" );

		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"__init__",
			Create,
			5,
			"Initialize the voxel texture with the given voxel data and channel.\n"
			"Raises ValueError if the channel does not exist on the voxel data.\n"
			":param voxelData: a Tr2VoxelData (default None)\n"
			":param shapeChannel: index of shape (SDF) channel in the voxel data (default is -1, unassigned)\n"
			":param shapeChannelScale: linear scale to apply to the shape channel data (default is 1.0)\n"
			":param shapeChannelOffset: linear offset to apply to the shape channel data (default is 0.0)\n"
			":param occupancyChannel: index of occupancy channel in the voxel data (default is -1, unassigned)" );

		MAP_METHOD_AND_WRAP(
			"LockBuild",
			LockBuild,
			"Pauses rebuilds on property changes until UnlockBuild is called. This is useful when multiple properties are being changed at once, to avoid unnecessary rebuilds.\n"
			"It is possible to call LockBuild multiple times, but UnlockBuild must be called the same number of times to unlock the build process." )
		MAP_METHOD_AND_WRAP(
			"UnlockBuild",
			UnlockBuild,
			"Unpauses geometry builds. If a rebuild was pending while locked, it will be triggered now." )
	EXPOSURE_END();
}