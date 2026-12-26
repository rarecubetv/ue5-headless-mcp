#include "HeadlessAssetImporter.h"
#include "HeadlessProceduralBuilder.h"

#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IAssetTools.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PhysicsEngine/BodySetup.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace UE::UnrealHeadlessMCP
{
	namespace
	{
		FString SanitizeAssetName(const FString& RawName, const FString& Fallback)
		{
			FString Out;
			Out.Reserve(RawName.Len());
			for (TCHAR C : RawName)
			{
				if (FChar::IsAlnum(C) || C == TEXT('_'))
				{
					Out.AppendChar(C);
				}
				else if (C == TEXT('-') || C == TEXT(' ') || C == TEXT('.'))
				{
					Out.AppendChar(TEXT('_'));
				}
			}
			if (Out.IsEmpty() || FChar::IsDigit(Out[0]))
			{
				Out = Fallback + (Out.IsEmpty() ? TEXT("") : (TEXT("_") + Out));
			}
			return Out;
		}

		FString NormalizeDestFolder(const FString& RawFolder)
		{
			FString Folder = RawFolder.IsEmpty() ? TEXT("/Game/Generated") : RawFolder;
			if (!Folder.StartsWith(TEXT("/")))
			{
				Folder = TEXT("/Game/") + Folder;
			}
			while (Folder.EndsWith(TEXT("/")) && Folder.Len() > 1)
			{
				Folder.LeftChopInline(1);
			}
			return Folder;
		}

		// Opens the package a new asset is created in. A bad path, or an asset of another class under the
		// same name, is a fatal error inside CreatePackage / NewObject and would take the daemon down.
		UPackage* OpenAssetPackage(const FString& PackagePath, const UClass* AssetClass, FString& OutError)
		{
			FText Reason;
			if (!FPackageName::IsValidLongPackageName(PackagePath, /*bIncludeReadOnlyRoots=*/false, &Reason))
			{
				OutError = FString::Printf(TEXT("Invalid destination '%s': %s"), *PackagePath, *Reason.ToString());
				return nullptr;
			}

			UPackage* Package = CreatePackage(*PackagePath);
			Package->FullyLoad();
			const UObject* Existing = FindObject<UObject>(Package, *FPackageName::GetShortName(PackagePath));
			if (Existing && Existing->GetClass() != AssetClass)
			{
				OutError = FString::Printf(TEXT("%s already exists as a %s. Use another asset_name."), *PackagePath, *Existing->GetClass()->GetName());
				return nullptr;
			}
			return Package;
		}

		bool SavePackageObject(UPackage* Package, UObject* Asset)
		{
			if (!Package || !Asset)
			{
				return false;
			}
			Package->MarkPackageDirty();
			FString Filename;
			if (!FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), Filename, FPackageName::GetAssetPackageExtension()))
			{
				return false;
			}
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.SaveFlags = SAVE_NoError;
			return UPackage::SavePackage(Package, Asset, *Filename, SaveArgs);
		}

		// glTF 2.0 right-handed Y-up meters -> Unreal Engine left-handed Z-up centimeters
		FORCEINLINE FVector3f ConvertGltfPositionToUE(const FVector3f& P, float ScaleCm)
		{
			return FVector3f(P.Z * ScaleCm, P.X * ScaleCm, P.Y * ScaleCm);
		}

		FORCEINLINE FVector3f ConvertGltfNormalToUE(const FVector3f& N)
		{
			return FVector3f(N.Z, N.X, N.Y).GetSafeNormal(1e-6f, FVector3f::UpVector);
		}

		struct FGltfAccessorView
		{
			const uint8* Data = nullptr;
			int32 Count = 0;
			int32 Stride = 0;
			int32 ComponentType = 0; // 5121=u8, 5123=u16, 5125=u32, 5126=f32
			int32 Components = 0;
		};

		int32 GetComponentByteSize(int32 ComponentType)
		{
			switch (ComponentType)
			{
			case 5120:
			case 5121: return 1;
			case 5122:
			case 5123: return 2;
			case 5125:
			case 5126: return 4;
			default:   return 0;
			}
		}

		int32 GetTypeComponentCount(const FString& TypeStr)
		{
			if (TypeStr == TEXT("SCALAR")) return 1;
			if (TypeStr == TEXT("VEC2"))   return 2;
			if (TypeStr == TEXT("VEC3"))   return 3;
			if (TypeStr == TEXT("VEC4"))   return 4;
			return 0;
		}

		bool ResolveGltfAccessor(
			const TSharedPtr<FJsonObject>& Root,
			const uint8* BinData,
			int32 BinLen,
			int32 AccessorIndex,
			FGltfAccessorView& OutView)
		{
			const TArray<TSharedPtr<FJsonValue>>* Accessors = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* BufferViews = nullptr;
			if (!Root->TryGetArrayField(TEXT("accessors"), Accessors) || !Root->TryGetArrayField(TEXT("bufferViews"), BufferViews))
			{
				return false;
			}
			if (!Accessors->IsValidIndex(AccessorIndex))
			{
				return false;
			}
			const TSharedPtr<FJsonObject> Acc = (*Accessors)[AccessorIndex]->AsObject();
			if (!Acc.IsValid())
			{
				return false;
			}

			int32 BufferViewIdx = -1;
			int32 Count = 0;
			int32 CompType = 0;
			int32 AccByteOffset = 0;
			FString TypeStr;
			if (!Acc->TryGetNumberField(TEXT("bufferView"), BufferViewIdx) ||
				!Acc->TryGetNumberField(TEXT("count"), Count) ||
				!Acc->TryGetNumberField(TEXT("componentType"), CompType) ||
				!Acc->TryGetStringField(TEXT("type"), TypeStr))
			{
				return false;
			}
			Acc->TryGetNumberField(TEXT("byteOffset"), AccByteOffset);

			if (!BufferViews->IsValidIndex(BufferViewIdx))
			{
				return false;
			}
			const TSharedPtr<FJsonObject> BV = (*BufferViews)[BufferViewIdx]->AsObject();
			if (!BV.IsValid())
			{
				return false;
			}

			int32 BvOffset = 0;
			int32 BvLength = 0;
			int32 BvStride = 0;
			BV->TryGetNumberField(TEXT("byteOffset"), BvOffset);
			BV->TryGetNumberField(TEXT("byteLength"), BvLength);
			BV->TryGetNumberField(TEXT("byteStride"), BvStride);

			const int32 CompSize = GetComponentByteSize(CompType);
			const int32 NumComps = GetTypeComponentCount(TypeStr);
			if (CompSize <= 0 || NumComps <= 0 || Count <= 0)
			{
				return false;
			}

			const int32 TightStride = CompSize * NumComps;
			const int32 FinalStride = (BvStride > 0) ? BvStride : TightStride;
			const int64 TotalOffset = static_cast<int64>(BvOffset) + AccByteOffset;
			const int64 EndOffset = TotalOffset + static_cast<int64>(FinalStride) * (Count - 1) + TightStride;
			if (TotalOffset < 0 || EndOffset > BinLen)
			{
				return false;
			}

			OutView.Data = BinData + TotalOffset;
			OutView.Count = Count;
			OutView.Stride = FinalStride;
			OutView.ComponentType = CompType;
			OutView.Components = NumComps;
			return true;
		}

		uint32 ReadScalarIndex(const FGltfAccessorView& View, int32 i)
		{
			const uint8* Ptr = View.Data + static_cast<SIZE_T>(i) * View.Stride;
			if (View.ComponentType == 5121) return *Ptr;
			if (View.ComponentType == 5123)
			{
				uint16 Val = 0;
				FMemory::Memcpy(&Val, Ptr, sizeof(uint16));
				return Val;
			}
			if (View.ComponentType == 5125)
			{
				uint32 Val = 0;
				FMemory::Memcpy(&Val, Ptr, sizeof(uint32));
				return Val;
			}
			return 0;
		}

		FVector3f ReadVec3f(const FGltfAccessorView& View, int32 i)
		{
			const uint8* Ptr = View.Data + static_cast<SIZE_T>(i) * View.Stride;
			float F[3] = { 0.0f, 0.0f, 0.0f };
			FMemory::Memcpy(F, Ptr, sizeof(float) * 3);
			return FVector3f(F[0], F[1], F[2]);
		}

		FVector2f ReadVec2f(const FGltfAccessorView& View, int32 i)
		{
			const uint8* Ptr = View.Data + static_cast<SIZE_T>(i) * View.Stride;
			float F[2] = { 0.0f, 0.0f };
			FMemory::Memcpy(F, Ptr, sizeof(float) * 2);
			return FVector2f(F[0], F[1]);
		}

		// Extracts an image bufferView by glTF image index
		bool ExtractImageByIndex(
			const TSharedPtr<FJsonObject>& Root,
			const uint8* BinData,
			int32 BinLen,
			int32 ImageIdx,
			TArray<uint8>& OutBytes)
		{
			const TArray<TSharedPtr<FJsonValue>>* Images = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* BufferViews = nullptr;
			if (!Root->TryGetArrayField(TEXT("images"), Images) || !Root->TryGetArrayField(TEXT("bufferViews"), BufferViews))
			{
				return false;
			}
			if (!Images->IsValidIndex(ImageIdx))
			{
				return false;
			}
			const TSharedPtr<FJsonObject> ImgObj = (*Images)[ImageIdx]->AsObject();
			if (!ImgObj.IsValid())
			{
				return false;
			}
			int32 BvIdx = -1;
			if (ImgObj->TryGetNumberField(TEXT("bufferView"), BvIdx) && BufferViews->IsValidIndex(BvIdx))
			{
				const TSharedPtr<FJsonObject> BV = (*BufferViews)[BvIdx]->AsObject();
				int32 Offset = 0;
				int32 Length = 0;
				if (!BV.IsValid())
				{
					return false;
				}
				BV->TryGetNumberField(TEXT("byteOffset"), Offset);
				BV->TryGetNumberField(TEXT("byteLength"), Length);
				if (Offset >= 0 && Length > 0 && static_cast<int64>(Offset) + Length <= BinLen)
				{
					OutBytes.SetNumUninitialized(Length);
					FMemory::Memcpy(OutBytes.GetData(), BinData + Offset, Length);
					return true;
				}
			}
			return false;
		}

		// Resolves glTF 2.0 material -> pbrMetallicRoughness.baseColorTexture -> textures[i].source -> images[s]
		// (Falls back to images[0] only when a GLB omits material texture bindings.)
		bool ExtractBaseColorTexture(
			const TSharedPtr<FJsonObject>& Root,
			const uint8* BinData,
			int32 BinLen,
			TArray<uint8>& OutBytes)
		{
			const TArray<TSharedPtr<FJsonValue>>* Materials = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Textures = nullptr;
			if (Root->TryGetArrayField(TEXT("materials"), Materials) && Materials &&
				Root->TryGetArrayField(TEXT("textures"), Textures) && Textures)
			{
				for (const TSharedPtr<FJsonValue>& MatVal : *Materials)
				{
					const TSharedPtr<FJsonObject> MatObj = MatVal.IsValid() ? MatVal->AsObject() : nullptr;
					const TSharedPtr<FJsonObject>* PbrObj = nullptr;
					if (!MatObj.IsValid() || !MatObj->TryGetObjectField(TEXT("pbrMetallicRoughness"), PbrObj) || !PbrObj || !PbrObj->IsValid())
					{
						continue;
					}
					const TSharedPtr<FJsonObject>* BaseTexInfo = nullptr;
					if (!(*PbrObj)->TryGetObjectField(TEXT("baseColorTexture"), BaseTexInfo) || !BaseTexInfo || !BaseTexInfo->IsValid())
					{
						continue;
					}
					int32 TexIdx = -1;
					if ((*BaseTexInfo)->TryGetNumberField(TEXT("index"), TexIdx) && Textures->IsValidIndex(TexIdx))
					{
						const TSharedPtr<FJsonObject> TexObj = (*Textures)[TexIdx]->AsObject();
						int32 SrcImgIdx = -1;
						if (TexObj.IsValid() && TexObj->TryGetNumberField(TEXT("source"), SrcImgIdx))
						{
							if (ExtractImageByIndex(Root, BinData, BinLen, SrcImgIdx, OutBytes))
							{
								return true;
							}
						}
					}
				}
			}

			// Fallback for simple GLBs without explicit material texture references
			return ExtractImageByIndex(Root, BinData, BinLen, 0, OutBytes);
		}
	}

	UMaterial* GetOrCreateTexturedPBRMaterial(bool bForceRebuild)
	{
		const FString PackagePath = TEXT("/Game/Materials/M_HeadlessTexturedPBR");
		const FString ObjectPath = TEXT("/Game/Materials/M_HeadlessTexturedPBR.M_HeadlessTexturedPBR");
		if (!bForceRebuild)
		{
			if (UMaterial* Existing = LoadObject<UMaterial>(nullptr, *ObjectPath))
			{
				return Existing;
			}
		}

		UPackage* Package = CreatePackage(*PackagePath);
		Package->FullyLoad();

		UMaterial* Mat = NewObject<UMaterial>(Package, TEXT("M_HeadlessTexturedPBR"), RF_Public | RF_Standalone);
		UMaterialEditorOnlyData* EditorData = Mat->GetEditorOnlyData();

		auto* TexParam = NewObject<UMaterialExpressionTextureSampleParameter2D>(Mat);
		TexParam->ParameterName = TEXT("BaseColorTexture");
		TexParam->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
		EditorData->ExpressionCollection.Expressions.Add(TexParam);

		auto* TintParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
		TintParam->ParameterName = TEXT("BaseColor");
		TintParam->DefaultValue = FLinearColor::White;
		EditorData->ExpressionCollection.Expressions.Add(TintParam);

		auto* MulBase = NewObject<UMaterialExpressionMultiply>(Mat);
		MulBase->A.Expression = TexParam;
		MulBase->B.Expression = TintParam;
		EditorData->ExpressionCollection.Expressions.Add(MulBase);
		EditorData->BaseColor.Expression = MulBase;

		auto* EmissiveParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
		EmissiveParam->ParameterName = TEXT("EmissiveColor");
		EmissiveParam->DefaultValue = FLinearColor::Black;
		EditorData->ExpressionCollection.Expressions.Add(EmissiveParam);
		EditorData->EmissiveColor.Expression = EmissiveParam;

		auto* MetallicParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
		MetallicParam->ParameterName = TEXT("Metallic");
		MetallicParam->DefaultValue = 0.05f;
		EditorData->ExpressionCollection.Expressions.Add(MetallicParam);
		EditorData->Metallic.Expression = MetallicParam;

		auto* RoughnessParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
		RoughnessParam->ParameterName = TEXT("Roughness");
		RoughnessParam->DefaultValue = 0.55f;
		EditorData->ExpressionCollection.Expressions.Add(RoughnessParam);
		EditorData->Roughness.Expression = RoughnessParam;

		Mat->PreEditChange(nullptr);
		Mat->PostEditChange();
		SavePackageObject(Package, Mat);
		return Mat;
	}

	UMaterial* GetOrCreateSkyboxMaterial(bool bForceRebuild)
	{
		const FString PackagePath = TEXT("/Game/Materials/M_HeadlessSkybox");
		const FString ObjectPath = TEXT("/Game/Materials/M_HeadlessSkybox.M_HeadlessSkybox");
		if (!bForceRebuild)
		{
			if (UMaterial* Existing = LoadObject<UMaterial>(nullptr, *ObjectPath))
			{
				return Existing;
			}
		}

		UPackage* Package = CreatePackage(*PackagePath);
		Package->FullyLoad();

		UMaterial* Mat = NewObject<UMaterial>(Package, TEXT("M_HeadlessSkybox"), RF_Public | RF_Standalone);
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		UMaterialEditorOnlyData* EditorData = Mat->GetEditorOnlyData();

		auto* TexParam = NewObject<UMaterialExpressionTextureSampleParameter2D>(Mat);
		TexParam->ParameterName = TEXT("SkyboxTexture");
		TexParam->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
		EditorData->ExpressionCollection.Expressions.Add(TexParam);

		auto* ExposureParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
		ExposureParam->ParameterName = TEXT("Exposure");
		ExposureParam->DefaultValue = 1.0f;
		EditorData->ExpressionCollection.Expressions.Add(ExposureParam);

		auto* MulEmissive = NewObject<UMaterialExpressionMultiply>(Mat);
		MulEmissive->A.Expression = TexParam;
		MulEmissive->B.Expression = ExposureParam;
		EditorData->ExpressionCollection.Expressions.Add(MulEmissive);
		EditorData->EmissiveColor.Expression = MulEmissive;

		Mat->PreEditChange(nullptr);
		Mat->PostEditChange();
		SavePackageObject(Package, Mat);
		return Mat;
	}

	UTexture2D* ImportTextureFromBytes(
		const TArray<uint8>& ImageBytes,
		const FString& DestFolder,
		const FString& AssetName,
		bool bSRGB,
		FString& OutError)
	{
		if (ImageBytes.IsEmpty())
		{
			OutError = TEXT("Image buffer is empty.");
			return nullptr;
		}

		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const EImageFormat Format = ImageWrapperModule.DetectImageFormat(ImageBytes.GetData(), ImageBytes.Num());
		if (Format == EImageFormat::Invalid)
		{
			OutError = TEXT("Unsupported or unrecognized image format (expected PNG/JPEG/BMP/TGA).");
			return nullptr;
		}

		TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(Format);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(ImageBytes.GetData(), ImageBytes.Num()))
		{
			OutError = TEXT("Failed to decode compressed image header.");
			return nullptr;
		}

		TArray<uint8> RawBGRA;
		if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, RawBGRA))
		{
			OutError = TEXT("Failed to decompress image pixels to BGRA8.");
			return nullptr;
		}

		const int32 Width = Wrapper->GetWidth();
		const int32 Height = Wrapper->GetHeight();
		const FString SafeFolder = NormalizeDestFolder(DestFolder);
		const FString SafeName = SanitizeAssetName(AssetName, TEXT("T_Generated"));
		const FString PackagePath = SafeFolder / SafeName;

		UPackage* Package = OpenAssetPackage(PackagePath, UTexture2D::StaticClass(), OutError);
		if (!Package)
		{
			return nullptr;
		}

		UTexture2D* Tex = NewObject<UTexture2D>(Package, *SafeName, RF_Public | RF_Standalone);
		Tex->SRGB = bSRGB;
		Tex->CompressionSettings = TC_Default;
		Tex->MipGenSettings = TMGS_FromTextureGroup;
		Tex->Source.Init(Width, Height, 1, 1, TSF_BGRA8, RawBGRA.GetData());
		Tex->UpdateResource();
		Tex->PostEditChange();

		if (!SavePackageObject(Package, Tex))
		{
			OutError = FString::Printf(TEXT("Failed to save texture package: %s"), *PackagePath);
			return nullptr;
		}

		return Tex;
	}

	FImportedAssetResult ImportTextureFromFile(
		const FString& FilePath,
		const FString& DestFolder,
		const FString& AssetName,
		bool bSRGB)
	{
		FImportedAssetResult Result;
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *FilePath))
		{
			Result.Error = FString::Printf(TEXT("Could not read image file: %s"), *FilePath);
			return Result;
		}

		const FString FinalName = AssetName.IsEmpty() ? FPaths::GetBaseFilename(FilePath) : AssetName;
		UTexture2D* Tex = ImportTextureFromBytes(Bytes, DestFolder, FinalName, bSRGB, Result.Error);
		if (!Tex)
		{
			return Result;
		}

		Result.bSuccess = true;
		Result.AssetPath = Tex->GetPathName();
		Result.AssetType = TEXT("Texture2D");
		return Result;
	}

	FImportedAssetResult ImportGlbStaticMesh(
		const FString& FilePath,
		const FString& DestFolder,
		const FString& AssetName,
		float UniformScale,
		bool bBuildCollision)
	{
		FImportedAssetResult Result;

		TArray<uint8> FileBytes;
		if (!FFileHelper::LoadFileToArray(FileBytes, *FilePath))
		{
			Result.Error = FString::Printf(TEXT("Could not read GLB file: %s"), *FilePath);
			return Result;
		}
		if (FileBytes.Num() < 20)
		{
			Result.Error = TEXT("GLB file is too small to contain a valid header.");
			return Result;
		}

		uint32 Magic = 0, Version = 0, TotalLength = 0;
		FMemory::Memcpy(&Magic, FileBytes.GetData() + 0, 4);
		FMemory::Memcpy(&Version, FileBytes.GetData() + 4, 4);
		FMemory::Memcpy(&TotalLength, FileBytes.GetData() + 8, 4);
		if (Magic != 0x46546C67 || Version != 2) // "glTF"
		{
			Result.Error = TEXT("Invalid GLB header (expected glTF 2.0 binary magic 0x46546C67).");
			return Result;
		}

		FString JsonText;
		const uint8* BinData = nullptr;
		int32 BinLen = 0;

		int64 Offset = 12;
		while (Offset + 8 <= FileBytes.Num())
		{
			uint32 ChunkLen = 0, ChunkType = 0;
			FMemory::Memcpy(&ChunkLen, FileBytes.GetData() + Offset, 4);
			FMemory::Memcpy(&ChunkType, FileBytes.GetData() + Offset + 4, 4);
			Offset += 8;
			if (Offset + ChunkLen > FileBytes.Num())
			{
				break;
			}
			if (ChunkType == 0x4E4F534A) // "JSON"
			{
				FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(FileBytes.GetData() + Offset), ChunkLen);
				JsonText = FString(Conv.Length(), Conv.Get());
			}
			else if (ChunkType == 0x004E4942) // "BIN\0"
			{
				BinData = FileBytes.GetData() + Offset;
				BinLen = static_cast<int32>(ChunkLen);
			}
			Offset += ChunkLen;
		}

		if (JsonText.IsEmpty() || !BinData || BinLen <= 0)
		{
			Result.Error = TEXT("GLB is missing required JSON or BIN chunk.");
			return Result;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Result.Error = TEXT("Failed to parse glTF JSON chunk.");
			return Result;
		}

		const TArray<TSharedPtr<FJsonValue>>* Meshes = nullptr;
		if (!Root->TryGetArrayField(TEXT("meshes"), Meshes) || !Meshes || Meshes->IsEmpty())
		{
			Result.Error = TEXT("GLB contains no meshes.");
			return Result;
		}

		// Accumulate all mesh primitives into one clean UE StaticMesh
		TArray<FVector3f> AllPositions;
		TArray<FVector3f> AllNormals;
		TArray<FVector2f> AllUVs;
		TArray<FIntVector> AllTris;
		bool bHasSourceNormals = true;

		const float ScaleCm = 100.0f * FMath::Max(UniformScale, 0.001f);

		for (const TSharedPtr<FJsonValue>& MeshVal : *Meshes)
		{
			const TSharedPtr<FJsonObject> MeshObj = MeshVal.IsValid() ? MeshVal->AsObject() : nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Prims = nullptr;
			if (!MeshObj.IsValid() || !MeshObj->TryGetArrayField(TEXT("primitives"), Prims) || !Prims)
			{
				continue;
			}

			for (const TSharedPtr<FJsonValue>& PrimVal : *Prims)
			{
				const TSharedPtr<FJsonObject> Prim = PrimVal.IsValid() ? PrimVal->AsObject() : nullptr;
				const TSharedPtr<FJsonObject>* AttrsObj = nullptr;
				if (!Prim.IsValid() || !Prim->TryGetObjectField(TEXT("attributes"), AttrsObj) || !AttrsObj || !AttrsObj->IsValid())
				{
					continue;
				}

				// Only triangle lists (glTF mode 4, also the default) can be read as triangles below
				int32 PrimMode = 4;
				if (Prim->TryGetNumberField(TEXT("mode"), PrimMode) && PrimMode != 4)
				{
					continue;
				}

				int32 PosIdx = -1;
				if (!(*AttrsObj)->TryGetNumberField(TEXT("POSITION"), PosIdx))
				{
					continue;
				}

				FGltfAccessorView PosView;
				if (!ResolveGltfAccessor(Root, BinData, BinLen, PosIdx, PosView) || PosView.ComponentType != 5126 || PosView.Components != 3)
				{
					continue;
				}

				FGltfAccessorView NormView;
				int32 NormIdx = -1;
				const bool bPrimHasNorm = (*AttrsObj)->TryGetNumberField(TEXT("NORMAL"), NormIdx)
					&& ResolveGltfAccessor(Root, BinData, BinLen, NormIdx, NormView)
					&& NormView.ComponentType == 5126 && NormView.Components == 3 && NormView.Count == PosView.Count;
				if (!bPrimHasNorm)
				{
					bHasSourceNormals = false;
				}

				FGltfAccessorView UvView;
				int32 UvIdx = -1;
				const bool bPrimHasUv = (*AttrsObj)->TryGetNumberField(TEXT("TEXCOORD_0"), UvIdx)
					&& ResolveGltfAccessor(Root, BinData, BinLen, UvIdx, UvView)
					&& UvView.ComponentType == 5126 && UvView.Components == 2 && UvView.Count == PosView.Count;

				const int32 BaseVert = AllPositions.Num();
				AllPositions.Reserve(BaseVert + PosView.Count);
				AllNormals.Reserve(BaseVert + PosView.Count);
				AllUVs.Reserve(BaseVert + PosView.Count);

				for (int32 i = 0; i < PosView.Count; ++i)
				{
					AllPositions.Add(ConvertGltfPositionToUE(ReadVec3f(PosView, i), ScaleCm));
					AllNormals.Add(bPrimHasNorm ? ConvertGltfNormalToUE(ReadVec3f(NormView, i)) : FVector3f::UpVector);
					AllUVs.Add(bPrimHasUv ? ReadVec2f(UvView, i) : FVector2f::ZeroVector);
				}

				int32 IndicesIdx = -1;
				if (Prim->TryGetNumberField(TEXT("indices"), IndicesIdx))
				{
					FGltfAccessorView IdxView;
					if (ResolveGltfAccessor(Root, BinData, BinLen, IndicesIdx, IdxView))
					{
						const uint32 NumPrimVerts = static_cast<uint32>(PosView.Count);
						for (int32 t = 0; t + 2 < IdxView.Count; t += 3)
						{
							const uint32 V0 = ReadScalarIndex(IdxView, t + 0);
							const uint32 V1 = ReadScalarIndex(IdxView, t + 1);
							const uint32 V2 = ReadScalarIndex(IdxView, t + 2);
							if (V0 < NumPrimVerts && V1 < NumPrimVerts && V2 < NumPrimVerts)
							{
								const int32 I0 = BaseVert + static_cast<int32>(V0);
								const int32 I1 = BaseVert + static_cast<int32>(V1);
								const int32 I2 = BaseVert + static_cast<int32>(V2);
								// Swapping I1/I2 converts glTF CCW right-handed winding to UE CW outward winding
								// (verified: Cross((Z,X,Y) axis swap preserves det=+1, so RH CCW -> LH CW needs swap)
								AllTris.Add(FIntVector(I0, I2, I1));
							}
						}
					}
				}
				else
				{
					for (int32 t = 0; t + 2 < PosView.Count; t += 3)
					{
						AllTris.Add(FIntVector(BaseVert + t, BaseVert + t + 2, BaseVert + t + 1));
					}
				}
			}
		}

		if (AllPositions.IsEmpty() || AllTris.IsEmpty())
		{
			Result.Error = TEXT("GLB contained no valid triangle geometry.");
			return Result;
		}

		// Compute area-weighted smooth normals if source GLB omitted NORMAL attributes
		if (!bHasSourceNormals)
		{
			AllNormals.Init(FVector3f::ZeroVector, AllPositions.Num());
			for (const FIntVector& T : AllTris)
			{
				const FVector3f N = FVector3f::CrossProduct(
					AllPositions[T.Z] - AllPositions[T.X],
					AllPositions[T.Y] - AllPositions[T.X]);
				AllNormals[T.X] += N;
				AllNormals[T.Y] += N;
				AllNormals[T.Z] += N;
			}
			for (FVector3f& N : AllNormals)
			{
				N = N.GetSafeNormal(1e-6f, FVector3f::UpVector);
			}
		}

		const FString SafeFolder = NormalizeDestFolder(DestFolder);
		const FString BaseName = AssetName.IsEmpty() ? FPaths::GetBaseFilename(FilePath) : AssetName;
		const FString SafeName = SanitizeAssetName(BaseName, TEXT("SM_Generated"));
		const FString PackagePath = SafeFolder / SafeName;

		// Check the destination before writing any of the texture and material packages
		UPackage* Package = OpenAssetPackage(PackagePath, UStaticMesh::StaticClass(), Result.Error);
		if (!Package)
		{
			return Result;
		}

		// Extract embedded baseColorTexture if present in GLB
		UMaterialInterface* AssignedMat = GetOrCreateHeadlessPBRMaterial();
		TArray<uint8> EmbeddedTexBytes;
		if (ExtractBaseColorTexture(Root, BinData, BinLen, EmbeddedTexBytes))
		{
			FString TexErr;
			if (UTexture2D* ImportedTex = ImportTextureFromBytes(EmbeddedTexBytes, SafeFolder / TEXT("Textures"), TEXT("T_") + SafeName, /*bSRGB=*/true, TexErr))
			{
				Result.TextureAssetPath = ImportedTex->GetPathName();
				const FString MatPkgPath = SafeFolder / (TEXT("MI_") + SafeName);
				if (UPackage* MatPkg = OpenAssetPackage(MatPkgPath, UMaterialInstanceConstant::StaticClass(), TexErr))
				{
					UMaterialInstanceConstant* MIC = NewObject<UMaterialInstanceConstant>(MatPkg, *(TEXT("MI_") + SafeName), RF_Public | RF_Standalone);
					MIC->SetParentEditorOnly(GetOrCreateTexturedPBRMaterial());
					MIC->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseColorTexture")), ImportedTex);
					MIC->PostEditChange();
					SavePackageObject(MatPkg, MIC);
					AssignedMat = MIC;
				}
			}
			Result.Warning = TexErr;
		}

		UStaticMesh* StaticMesh = NewObject<UStaticMesh>(Package, *SafeName, RF_Public | RF_Standalone);
		StaticMesh->GetStaticMaterials().Add(FStaticMaterial(AssignedMat, FName(TEXT("MainMaterial"))));

		FMeshDescription MeshDesc;
		FStaticMeshAttributes Attrs(MeshDesc);
		Attrs.Register();

		MeshDesc.ReserveNewVertices(AllPositions.Num());
		MeshDesc.ReserveNewVertexInstances(AllTris.Num() * 3);
		MeshDesc.ReserveNewPolygons(AllTris.Num());

		const FPolygonGroupID PolyGroup = MeshDesc.CreatePolygonGroup();
		Attrs.GetPolygonGroupMaterialSlotNames()[PolyGroup] = FName(TEXT("MainMaterial"));

		TArray<FVertexID> VertexIDs;
		VertexIDs.SetNumUninitialized(AllPositions.Num());
		TVertexAttributesRef<FVector3f> VertexPositions = Attrs.GetVertexPositions();
		for (int32 i = 0; i < AllPositions.Num(); ++i)
		{
			const FVertexID VID = MeshDesc.CreateVertex();
			VertexIDs[i] = VID;
			VertexPositions[VID] = AllPositions[i];
		}

		TVertexInstanceAttributesRef<FVector3f> Normals = Attrs.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attrs.GetVertexInstanceUVs();
		UVs.SetNumChannels(1);

		for (const FIntVector& T : AllTris)
		{
			TArray<FVertexInstanceID> TriInstances;
			TriInstances.Reserve(3);
			const int32 Idx[3] = { T.X, T.Y, T.Z };
			for (int32 c = 0; c < 3; ++c)
			{
				const FVertexInstanceID VI = MeshDesc.CreateVertexInstance(VertexIDs[Idx[c]]);
				Normals[VI] = AllNormals[Idx[c]];
				UVs.Set(VI, 0, AllUVs[Idx[c]]);
				TriInstances.Add(VI);
			}
			MeshDesc.CreateTriangle(PolyGroup, TriInstances);
		}

		UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
		BuildParams.bBuildSimpleCollision = bBuildCollision;
		BuildParams.bFastBuild = true;
		StaticMesh->BuildFromMeshDescriptions({ &MeshDesc }, BuildParams);

		if (bBuildCollision)
		{
			StaticMesh->CreateBodySetup();
			if (UBodySetup* BodySetup = StaticMesh->GetBodySetup())
			{
				BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
				BodySetup->InvalidatePhysicsData();
				BodySetup->CreatePhysicsMeshes();
			}
		}

		StaticMesh->bGenerateMeshDistanceField = true;
		StaticMesh->PostEditChange();

		if (!SavePackageObject(Package, StaticMesh))
		{
			Result.Error = FString::Printf(TEXT("Failed to save StaticMesh package: %s"), *PackagePath);
			return Result;
		}

		Result.bSuccess = true;
		Result.AssetPath = StaticMesh->GetPathName();
		Result.AssetType = TEXT("StaticMesh");
		Result.VertexCount = AllPositions.Num();
		Result.TriangleCount = AllTris.Num();
		return Result;
	}

	FImportedAssetResult ImportExternalAsset(
		const FString& FilePath,
		const FString& DestFolder,
		const FString& AssetName,
		float UniformScale,
		bool bBuildCollision)
	{
		FImportedAssetResult Result;
		if (!FPaths::FileExists(FilePath))
		{
			Result.Error = FString::Printf(TEXT("Source file does not exist: %s"), *FilePath);
			return Result;
		}

		const FString Ext = FPaths::GetExtension(FilePath).ToLower();
		if (Ext == TEXT("glb"))
		{
			return ImportGlbStaticMesh(FilePath, DestFolder, AssetName, UniformScale, bBuildCollision);
		}
		if (Ext == TEXT("png") || Ext == TEXT("jpg") || Ext == TEXT("jpeg") || Ext == TEXT("bmp") || Ext == TEXT("tga"))
		{
			return ImportTextureFromFile(FilePath, DestFolder, AssetName, /*bSRGB=*/true);
		}

		// Generic fallback via UE AssetTools (for .fbx, .wav, .hdr, etc. when corresponding plugins are enabled)
		const FString SafeFolder = NormalizeDestFolder(DestFolder);
		const FString SafeName = SanitizeAssetName(AssetName.IsEmpty() ? FPaths::GetBaseFilename(FilePath) : AssetName, TEXT("ImportedAsset"));

		UAssetImportTask* Task = NewObject<UAssetImportTask>();
		Task->Filename = FilePath;
		Task->DestinationPath = SafeFolder;
		Task->DestinationName = SafeName;
		Task->bAutomated = true;
		Task->bReplaceExisting = true;
		Task->bSave = true;

		FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
		AssetToolsModule.Get().ImportAssetTasks({ Task });

		if (Task->ImportedObjectPaths.IsEmpty())
		{
			Result.Error = FString::Printf(TEXT("No importer handled extension '.%s' (use .glb/.png/.jpg natively, or enable Interchange/FBX plugin)."), *Ext);
			return Result;
		}

		Result.bSuccess = true;
		Result.AssetPath = Task->ImportedObjectPaths[0];
		Result.AssetType = TEXT("AssetToolsImport");
		return Result;
	}
}
