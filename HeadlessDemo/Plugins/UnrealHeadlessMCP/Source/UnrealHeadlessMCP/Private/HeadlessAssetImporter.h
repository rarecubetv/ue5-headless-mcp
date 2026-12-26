#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UStaticMesh;
class UTexture2D;

namespace UE::UnrealHeadlessMCP
{
	struct FImportedAssetResult
	{
		bool bSuccess = false;
		FString AssetPath;
		FString AssetType;
		FString TextureAssetPath;
		int32 VertexCount = 0;
		int32 TriangleCount = 0;
		FString Error;
		/** Set when the asset was imported but something was left out, such as an unreadable embedded texture. */
		FString Warning;
	};

	/** Creates (or loads) /Game/Materials/M_HeadlessTexturedPBR for imported .glb / fal.ai textured meshes. */
	UMaterial* GetOrCreateTexturedPBRMaterial(bool bForceRebuild = false);

	/** Creates (or loads) /Game/Materials/M_HeadlessSkybox (unlit two-sided equirectangular skybox material). */
	UMaterial* GetOrCreateSkyboxMaterial(bool bForceRebuild = false);

	/** Headlessly decodes PNG/JPEG/BMP/TGA bytes into a persistent UTexture2D .uasset (works under -nullrhi). */
	UTexture2D* ImportTextureFromBytes(
		const TArray<uint8>& ImageBytes,
		const FString& DestFolder,
		const FString& AssetName,
		bool bSRGB,
		FString& OutError);

	/** Headlessly imports a PNG/JPEG/BMP/TGA file into a persistent UTexture2D .uasset. */
	FImportedAssetResult ImportTextureFromFile(
		const FString& FilePath,
		const FString& DestFolder,
		const FString& AssetName,
		bool bSRGB = true);

	/**
	 * Headlessly imports a glTF 2.0 binary (.glb) file (e.g. from fal.ai Hunyuan3D / Trellis / Rodin / Blender)
	 * directly into a persistent UStaticMesh .uasset with converted UE Z-up cm coordinates, embedded baseColorTexture
	 * extraction, per-poly collision (CTF_UseComplexAsSimple), and Mesh Distance Fields — 100% under -nullrhi.
	 */
	FImportedAssetResult ImportGlbStaticMesh(
		const FString& FilePath,
		const FString& DestFolder,
		const FString& AssetName,
		float UniformScale = 1.0f,
		bool bBuildCollision = true);

	/**
	 * Unified headless importer dispatching .glb (native binary glTF 2.0), .png/.jpg/.tga/.bmp (ImageWrapper),
	 * and falling back to UAssetImportTask / AssetTools for any other supported engine format (.fbx, .wav, .hdr).
	 */
	FImportedAssetResult ImportExternalAsset(
		const FString& FilePath,
		const FString& DestFolder,
		const FString& AssetName,
		float UniformScale = 1.0f,
		bool bBuildCollision = true);
}
