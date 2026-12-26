#include "UnrealHeadlessMCPTools.h"
#include "UnrealHeadlessMCPModule.h"
#include "HeadlessAssetImporter.h"
#include "HeadlessProceduralBuilder.h"

#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolTool.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolToolResults.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/SpotLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/EngineVersion.h"
#include "Misc/PackageName.h"
#include "RHI.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::UnrealHeadlessMCP
{
	namespace
	{
		UWorld* GetActiveEditorWorld()
		{
			if (GEditor)
			{
				if (UWorld* World = GEditor->GetEditorWorldContext().World())
				{
					return World;
				}
				GEditor->NewMap(/*bIsPartitionedWorld=*/false);
				return GEditor->GetEditorWorldContext().World();
			}
			return GWorld;
		}

		FString SerializeJson(const TSharedRef<FJsonObject>& Obj)
		{
			FString Output;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
			FJsonSerializer::Serialize(Obj, Writer);
			return Output;
		}

		bool ReadVector3(const TSharedPtr<FJsonObject>& Parent, const TCHAR* FieldName, FVector& OutVec)
		{
			if (!Parent.IsValid())
			{
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (Parent->TryGetArrayField(FieldName, Arr) && Arr && Arr->Num() >= 3)
			{
				double V[3] = { 0.0, 0.0, 0.0 };
				for (int32 i = 0; i < 3; ++i)
				{
					if (!(*Arr)[i].IsValid() || !(*Arr)[i]->TryGetNumber(V[i]))
					{
						return false;
					}
				}
				OutVec = FVector(V[0], V[1], V[2]);
				return true;
			}
			return false;
		}

		bool ReadRotator(const TSharedPtr<FJsonObject>& Parent, const TCHAR* FieldName, FRotator& OutRot)
		{
			FVector Vec = FVector::ZeroVector;
			if (ReadVector3(Parent, FieldName, Vec))
			{
				OutRot = FRotator(Vec.X, Vec.Y, Vec.Z);
				return true;
			}
			return false;
		}

		FLinearColor ReadColor(const TSharedPtr<FJsonObject>& Parent, const TCHAR* FieldName, const FLinearColor& DefaultColor)
		{
			FVector Vec = FVector::ZeroVector;
			if (ReadVector3(Parent, FieldName, Vec))
			{
				return FLinearColor(static_cast<float>(Vec.X), static_cast<float>(Vec.Y), static_cast<float>(Vec.Z), 1.0f);
			}
			return DefaultColor;
		}

		FString ResolvePrimitiveMeshPath(const FString& ShapeOrPath)
		{
			if (ShapeOrPath.StartsWith(TEXT("/")))
			{
				return ShapeOrPath;
			}
			const FString Lower = ShapeOrPath.ToLower();
			if (Lower == TEXT("sphere"))   return TEXT("/Engine/BasicShapes/Sphere.Sphere");
			if (Lower == TEXT("cylinder")) return TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
			if (Lower == TEXT("cone"))     return TEXT("/Engine/BasicShapes/Cone.Cone");
			if (Lower == TEXT("plane"))    return TEXT("/Engine/BasicShapes/Plane.Plane");
			return TEXT("/Engine/BasicShapes/Cube.Cube");
		}

		// Turns a map package path into a filename. Checked first, because the conversion alone would follow ".." out of the project.
		bool ResolveMapFilename(const FString& MapPath, FString& OutFilename, FString& OutError)
		{
			FText Reason;
			if (!FPackageName::IsValidLongPackageName(MapPath, /*bIncludeReadOnlyRoots=*/false, &Reason))
			{
				OutError = FString::Printf(TEXT("Invalid map path '%s': %s"), *MapPath, *Reason.ToString());
				return false;
			}
			if (!FPackageName::TryConvertLongPackageNameToFilename(MapPath, OutFilename, FPackageName::GetMapPackageExtension()))
			{
				OutError = FString::Printf(TEXT("Invalid map path: %s"), *MapPath);
				return false;
			}
			return true;
		}

		// Documents one more property of a tool's input schema
		void AddSchemaProperty(FJsonDomBuilder::FObject& Props, const TCHAR* Name, const TCHAR* Type, const TCHAR* Description)
		{
			FJsonDomBuilder::FObject Prop;
			Prop.Set(TEXT("type"), Type);
			Prop.Set(TEXT("description"), Description);
			Props.Set(Name, Prop);
		}

		// Same for a list. Strict MCP clients refuse an array that does not say what its items are.
		void AddSchemaArray(FJsonDomBuilder::FObject& Props, const TCHAR* Name, const TCHAR* ItemType, const TCHAR* Description)
		{
			FJsonDomBuilder::FObject Items;
			Items.Set(TEXT("type"), ItemType);
			FJsonDomBuilder::FObject Prop;
			Prop.Set(TEXT("type"), TEXT("array"));
			Prop.Set(TEXT("items"), Items);
			Prop.Set(TEXT("description"), Description);
			Props.Set(Name, Prop);
		}

		void AddTransformProperties(FJsonDomBuilder::FObject& Props)
		{
			AddSchemaArray(Props, TEXT("location"), TEXT("number"), TEXT("[x, y, z] in cm."));
			AddSchemaArray(Props, TEXT("rotation"), TEXT("number"), TEXT("[pitch, yaw, roll] in degrees."));
			AddSchemaArray(Props, TEXT("scale"), TEXT("number"), TEXT("[x, y, z] scale."));
			AddSchemaArray(Props, TEXT("tags"), TEXT("string"), TEXT("Actor tags; replaces the tags it has."));
		}

		FJsonDomBuilder::FArray RequiredField(const TCHAR* Name)
		{
			FJsonDomBuilder::FArray Required;
			Required.Add(Name);
			return Required;
		}

		TArray<TSharedPtr<FJsonValue>> MakeVectorJson(const FVector& V)
		{
			return {
				MakeShared<FJsonValueNumber>(V.X),
				MakeShared<FJsonValueNumber>(V.Y),
				MakeShared<FJsonValueNumber>(V.Z)
			};
		}

		AActor* FindActorByLabel(UWorld* World, const FString& Label)
		{
			if (!World || Label.IsEmpty())
			{
				return nullptr;
			}
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (IsValid(*It) && (*It)->GetActorLabel().Equals(Label, ESearchCase::CaseSensitive))
				{
					return *It;
				}
			}
			return nullptr;
		}

		bool ApplyGameModeOverride(UWorld* World, const FString& ClassPath, FString& OutError)
		{
			if (!World || ClassPath.IsEmpty())
			{
				OutError = TEXT("Invalid world or empty game_mode class path.");
				return false;
			}
			UClass* LoadedClass = LoadClass<AGameModeBase>(nullptr, *ClassPath);
			if (!LoadedClass)
			{
				OutError = FString::Printf(TEXT("Could not load GameMode class: %s"), *ClassPath);
				return false;
			}
			if (AWorldSettings* WS = World->GetWorldSettings())
			{
				WS->DefaultGameMode = LoadedClass;
				WS->MarkPackageDirty();
				return true;
			}
			OutError = TEXT("WorldSettings unavailable on active world.");
			return false;
		}

		void ApplyActorTags(AActor* Actor, const TSharedPtr<FJsonObject>& Spec)
		{
			if (!Actor || !Spec.IsValid())
			{
				return;
			}
			const TArray<TSharedPtr<FJsonValue>>* TagsArr = nullptr;
			if (Spec->TryGetArrayField(TEXT("tags"), TagsArr) && TagsArr)
			{
				Actor->Tags.Reset();
				for (const TSharedPtr<FJsonValue>& V : *TagsArr)
				{
					FString TagStr;
					if (V.IsValid() && V->TryGetString(TagStr) && !TagStr.IsEmpty())
					{
						Actor->Tags.AddUnique(FName(*TagStr));
					}
				}
			}
		}

		void ApplySurfaceMaterial(AStaticMeshActor* MeshActor, UStaticMeshComponent* MeshComp, const TSharedPtr<FJsonObject>& Spec)
		{
			if (!MeshActor || !MeshComp || !Spec.IsValid())
			{
				return;
			}

			FVector ColorVec = FVector::ZeroVector;
			FVector EmissiveVec = FVector::ZeroVector;
			double MetallicVal = 0.0;
			double RoughnessVal = 0.65;
			double NoiseStrengthVal = 0.35;
			FString TextureAssetPath;

			const bool bHasColor = ReadVector3(Spec, TEXT("color"), ColorVec);
			const bool bHasEmissive = ReadVector3(Spec, TEXT("emissive"), EmissiveVec);
			const bool bHasMetallic = Spec->TryGetNumberField(TEXT("metallic"), MetallicVal);
			const bool bHasRoughness = Spec->TryGetNumberField(TEXT("roughness"), RoughnessVal);
			const bool bHasNoiseStrength = Spec->TryGetNumberField(TEXT("noise_strength"), NoiseStrengthVal);
			const bool bHasTexture = Spec->TryGetStringField(TEXT("texture"), TextureAssetPath) && !TextureAssetPath.IsEmpty();

			if (!bHasColor && !bHasEmissive && !bHasMetallic && !bHasRoughness && !bHasNoiseStrength && !bHasTexture)
			{
				return;
			}

			UMaterial* MasterMat = bHasTexture ? GetOrCreateTexturedPBRMaterial() : GetOrCreateHeadlessPBRMaterial();
			if (!MasterMat)
			{
				return;
			}

			UMaterialInstanceConstant* MIC = NewObject<UMaterialInstanceConstant>(MeshActor);
			MIC->SetParentEditorOnly(MasterMat);

			if (bHasTexture)
			{
				if (UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *TextureAssetPath))
				{
					MIC->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseColorTexture")), Tex);
				}
			}
			if (bHasColor)
			{
				MIC->SetVectorParameterValueEditorOnly(
					FMaterialParameterInfo(TEXT("BaseColor")),
					FLinearColor(static_cast<float>(ColorVec.X), static_cast<float>(ColorVec.Y), static_cast<float>(ColorVec.Z), 1.0f));
			}
			if (bHasEmissive)
			{
				MIC->SetVectorParameterValueEditorOnly(
					FMaterialParameterInfo(TEXT("EmissiveColor")),
					FLinearColor(static_cast<float>(EmissiveVec.X), static_cast<float>(EmissiveVec.Y), static_cast<float>(EmissiveVec.Z), 1.0f));
			}
			if (bHasMetallic)
			{
				MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Metallic")), static_cast<float>(MetallicVal));
			}
			if (bHasRoughness)
			{
				MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), static_cast<float>(RoughnessVal));
			}
			if (bHasNoiseStrength && !bHasTexture)
			{
				MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("NoiseStrength")), static_cast<float>(NoiseStrengthVal));
			}
			MIC->PostEditChange();
			MeshComp->SetMaterial(0, MIC);
		}

		UStaticMesh* ResolveMeshFromSpec(
			const TSharedPtr<FJsonObject>& Spec,
			bool bRebuildAssets,
			FString& OutWarning)
		{
			// Support inline external .glb import directly via "source_file"
			FString SourceFile;
			if (Spec->TryGetStringField(TEXT("source_file"), SourceFile) && !SourceFile.IsEmpty())
			{
				FString DestFolder = TEXT("/Game/Generated");
				Spec->TryGetStringField(TEXT("dest_folder"), DestFolder);
				FString AssetName;
				Spec->TryGetStringField(TEXT("asset_name"), AssetName);
				if (AssetName.IsEmpty())
				{
					Spec->TryGetStringField(TEXT("label"), AssetName);
				}
				double ImportScale = 1.0;
				Spec->TryGetNumberField(TEXT("import_scale"), ImportScale);
				bool bCollision = true;
				Spec->TryGetBoolField(TEXT("collision"), bCollision);

				const FImportedAssetResult Imp = ImportExternalAsset(SourceFile, DestFolder, AssetName, static_cast<float>(ImportScale), bCollision);
				if (!Imp.bSuccess)
				{
					OutWarning = Imp.Error;
					return nullptr;
				}
				OutWarning = Imp.Warning;
				UStaticMesh* Imported = LoadObject<UStaticMesh>(nullptr, *Imp.AssetPath);
				if (!Imported)
				{
					OutWarning = FString::Printf(TEXT("%s was not imported as a StaticMesh"), *SourceFile);
				}
				return Imported;
			}

			FString ShapeOrMesh = TEXT("Cube");
			Spec->TryGetStringField(TEXT("shape_or_mesh"), ShapeOrMesh);
			if (UStaticMesh* Proc = GetOrCreateProceduralMesh(ShapeOrMesh, bRebuildAssets))
			{
				return Proc;
			}
			const FString MeshPath = ResolvePrimitiveMeshPath(ShapeOrMesh);
			UStaticMesh* Loaded = LoadObject<UStaticMesh>(nullptr, *MeshPath);
			if (!Loaded)
			{
				OutWarning = FString::Printf(TEXT("Could not load mesh: %s"), *MeshPath);
			}
			return Loaded;
		}

		AStaticMeshActor* SpawnOrUpdateSkyboxSphere(UWorld* World, UTexture2D* SkyTex, float Exposure, const FString& Label)
		{
			if (!World || !SkyTex)
			{
				return nullptr;
			}

			UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			UMaterial* SkyMaster = GetOrCreateSkyboxMaterial();
			if (!SphereMesh || !SkyMaster)
			{
				return nullptr;
			}

			AStaticMeshActor* SkyActor = Cast<AStaticMeshActor>(FindActorByLabel(World, Label));
			if (!SkyActor)
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				SkyActor = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
				if (!SkyActor)
				{
					return nullptr;
				}
				SkyActor->SetActorLabel(Label);
			}

			UStaticMeshComponent* MeshComp = SkyActor->GetStaticMeshComponent();
			MeshComp->SetMobility(EComponentMobility::Movable);
			MeshComp->SetStaticMesh(SphereMesh);
			MeshComp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			MeshComp->SetCastShadow(false);
			SkyActor->SetActorScale3D(FVector(500.0, 500.0, 500.0));

			UMaterialInstanceConstant* MIC = NewObject<UMaterialInstanceConstant>(SkyActor);
			MIC->SetParentEditorOnly(SkyMaster);
			MIC->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("SkyboxTexture")), SkyTex);
			MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Exposure")), Exposure);
			MIC->PostEditChange();
			MeshComp->SetMaterial(0, MIC);
			return SkyActor;
		}

		// ---------------------------------------------------------------------
		// 1. headless_status
		// ---------------------------------------------------------------------
		struct FHeadlessStatusTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_status"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Returns runtime status of the ue5-headless-mcp daemon: EULA disclosure, UE version, RHI mode, RAM usage, uptime, active world, and MCP tool count.");
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
				const UWorld* World = GetActiveEditorWorld();
				int32 ActorCount = 0;
				if (World)
				{
					for (TActorIterator<AActor> It(World); It; ++It)
					{
						++ActorCount;
					}
				}

				IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get();
				const FModelContextProtocolServer* Server = McpModule ? McpModule->GetServer() : nullptr;

				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetStringField(TEXT("fork_notice"), FUnrealHeadlessMCPModule::ForkDisclosureText);
				Out->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
				Out->SetStringField(TEXT("rhi"), GDynamicRHI ? FString(GDynamicRHI->GetName()) : TEXT("NullRHI"));
				Out->SetBoolField(TEXT("is_commandlet"), IsRunningCommandlet());
				Out->SetNumberField(TEXT("uptime_seconds"), FPlatformTime::Seconds() - FUnrealHeadlessMCPModule::GetStartTimeSeconds());
				Out->SetNumberField(TEXT("used_physical_mb"), static_cast<double>(MemStats.UsedPhysical) / (1024.0 * 1024.0));
				Out->SetNumberField(TEXT("peak_used_physical_mb"), static_cast<double>(MemStats.PeakUsedPhysical) / (1024.0 * 1024.0));
				Out->SetStringField(TEXT("world_name"), World ? World->GetName() : TEXT("None"));
				Out->SetNumberField(TEXT("actor_count"), ActorCount);
				Out->SetStringField(TEXT("mcp_url"), Server ? Server->GetUrl() : TEXT(""));
				Out->SetNumberField(TEXT("registered_tools"), McpModule ? McpModule->GetTools().Num() : 0);

				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 2. headless_inspect_scene
		// ---------------------------------------------------------------------
		struct FHeadlessInspectSceneTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_inspect_scene"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Exports all actors in the active Unreal world (label, class, transform, tags, mesh, light intensity/color, and WorldSettings GameMode) as clean Git-diffable JSON.");
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				UWorld* World = GetActiveEditorWorld();
				if (!World)
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("No active editor world available."));
				}

				TArray<TSharedPtr<FJsonValue>> ActorsArray;
				for (TActorIterator<AActor> It(World); It; ++It)
				{
					AActor* Actor = *It;
					if (!IsValid(Actor))
					{
						continue;
					}

					TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
					Item->SetStringField(TEXT("label"), Actor->GetActorLabel());
					Item->SetStringField(TEXT("name"), Actor->GetName());
					Item->SetStringField(TEXT("class"), Actor->GetClass()->GetName());

					const FTransform Xform = Actor->GetActorTransform();
					Item->SetArrayField(TEXT("location"), MakeVectorJson(Xform.GetLocation()));
					const FRotator Rot = Xform.Rotator();
					Item->SetArrayField(TEXT("rotation"), MakeVectorJson(FVector(Rot.Pitch, Rot.Yaw, Rot.Roll)));
					Item->SetArrayField(TEXT("scale"), MakeVectorJson(Xform.GetScale3D()));

					if (!Actor->Tags.IsEmpty())
					{
						TArray<TSharedPtr<FJsonValue>> TagVals;
						for (const FName& T : Actor->Tags)
						{
							TagVals.Add(MakeShared<FJsonValueString>(T.ToString()));
						}
						Item->SetArrayField(TEXT("tags"), TagVals);
					}

					if (const AStaticMeshActor* MeshActor = Cast<AStaticMeshActor>(Actor))
					{
						if (const UStaticMeshComponent* Comp = MeshActor->GetStaticMeshComponent())
						{
							if (const UStaticMesh* Mesh = Comp->GetStaticMesh())
							{
								Item->SetStringField(TEXT("mesh"), Mesh->GetPathName());
							}
						}
					}

					if (const ULightComponent* LightComp = Actor->FindComponentByClass<ULightComponent>())
					{
						Item->SetNumberField(TEXT("intensity"), LightComp->Intensity);
						const FLinearColor Color = LightComp->GetLightColor();
						Item->SetArrayField(TEXT("color"), MakeVectorJson(FVector(Color.R, Color.G, Color.B)));
					}

					ActorsArray.Add(MakeShared<FJsonValueObject>(Item));
				}

				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetStringField(TEXT("world"), World->GetName());
				if (AWorldSettings* WS = World->GetWorldSettings())
				{
					Out->SetStringField(TEXT("game_mode"), WS->DefaultGameMode ? WS->DefaultGameMode->GetPathName() : TEXT("Default"));
				}
				Out->SetNumberField(TEXT("count"), ActorsArray.Num());
				Out->SetArrayField(TEXT("actors"), ActorsArray);
				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 3. headless_apply_scene (Declarative "Unreal as Code" Scene Builder)
		// ---------------------------------------------------------------------
		struct FHeadlessApplySceneTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_apply_scene"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Declaratively builds a UE 5.9 level from JSON: procedural/static/GLB meshes, PBR/emissive/textured materials, lights, SkyAtmosphere, SkyLight, Fog, Lumen PostProcess, GameMode override, PlayerStart, tags, and .umap save.");
			}

			virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
			{
				FJsonDomBuilder::FObject Props;

				FJsonDomBuilder::FObject ClearProp;
				ClearProp.Set(TEXT("type"), TEXT("boolean"));
				ClearProp.Set(TEXT("description"), TEXT("If true, creates a fresh blank map before spawning actors."));
				Props.Set(TEXT("clear_existing"), ClearProp);

				FJsonDomBuilder::FObject GameModeProp;
				GameModeProp.Set(TEXT("type"), TEXT("string"));
				GameModeProp.Set(TEXT("description"), TEXT("Optional GameMode class path (e.g. /Script/HeadlessDemo.HeadlessDemoGameMode)."));
				Props.Set(TEXT("game_mode"), GameModeProp);

				AddSchemaArray(Props, TEXT("actors"), TEXT("object"), TEXT("Mesh/primitive/GLB actors: {label, shape_or_mesh|source_file, location, rotation, scale, color, emissive, metallic, roughness, noise_strength, texture, collision, tags}"));
				AddSchemaArray(Props, TEXT("lights"), TEXT("object"), TEXT("Lights: {label, type:'Directional'|'Point'|'Spot', location, rotation, intensity, color, attenuation_radius, atmosphere_sun}"));
				AddSchemaProperty(Props, TEXT("player_start"), TEXT("object"), TEXT("Optional PlayerStart: {location, rotation}"));
				AddSchemaProperty(Props, TEXT("sky_atmosphere"), TEXT("boolean"), TEXT("If true, adds a SkyAtmosphere."));
				AddSchemaProperty(Props, TEXT("sky_light"), TEXT("object"), TEXT("Optional SkyLight: {intensity, color, realtime_capture}"));
				AddSchemaProperty(Props, TEXT("fog"), TEXT("object"), TEXT("Optional height fog: {density, color, height_falloff, volumetric}"));
				AddSchemaProperty(Props, TEXT("post_process"), TEXT("object"), TEXT("Optional Lumen post process: {bloom_intensity, saturation, contrast, vignette, exposure_bias}"));
				AddSchemaProperty(Props, TEXT("skybox_file"), TEXT("string"), TEXT("Optional local equirectangular .png/.jpg to apply as a skybox."));
				AddSchemaProperty(Props, TEXT("rebuild_assets"), TEXT("boolean"), TEXT("If true, regenerates the kit's procedural meshes and master material instead of reusing the saved ones."));

				FJsonDomBuilder::FObject SaveProp;
				SaveProp.Set(TEXT("type"), TEXT("string"));
				SaveProp.Set(TEXT("description"), TEXT("Optional package path (e.g. /Game/Maps/NeonArena) to save the resulting .umap."));
				Props.Set(TEXT("save_map"), SaveProp);

				FJsonDomBuilder::FObject Schema;
				Schema.Set(TEXT("type"), TEXT("object"));
				Schema.Set(TEXT("properties"), Props);
				return Schema.AsJsonObject().ToSharedPtr();
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				if (!Params.IsValid())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected JSON scene spec object."));
				}

				bool bClearExisting = false;
				Params->TryGetBoolField(TEXT("clear_existing"), bClearExisting);
				if (bClearExisting && GEditor)
				{
					GEditor->NewMap(/*bIsPartitionedWorld=*/false);
				}

				bool bRebuildAssets = false;
				Params->TryGetBoolField(TEXT("rebuild_assets"), bRebuildAssets);
				if (bRebuildAssets)
				{
					GetOrCreateHeadlessPBRMaterial(/*bForceRebuild=*/true);
				}

				UWorld* World = GetActiveEditorWorld();
				if (!World)
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Failed to acquire active editor world."));
				}

				int32 SpawnedMeshes = 0;
				int32 SpawnedLights = 0;
				TArray<TSharedPtr<FJsonValue>> Warnings;

				// Optional per-map GameMode override on WorldSettings
				FString GameModePath;
				if (Params->TryGetStringField(TEXT("game_mode"), GameModePath) && !GameModePath.IsEmpty())
				{
					FString GmErr;
					if (!ApplyGameModeOverride(World, GameModePath, GmErr))
					{
						Warnings.Add(MakeShared<FJsonValueString>(GmErr));
					}
				}

				// Optional equirectangular skybox image file (e.g. generated by fal.ai Flux)
				FString SkyboxFile;
				if (Params->TryGetStringField(TEXT("skybox_file"), SkyboxFile) && !SkyboxFile.IsEmpty())
				{
					const FImportedAssetResult SkyImp = ImportTextureFromFile(SkyboxFile, TEXT("/Game/Generated/Skyboxes"), TEXT("T_GeneratedSkybox"), true);
					if (SkyImp.bSuccess)
					{
						if (UTexture2D* SkyTex = LoadObject<UTexture2D>(nullptr, *SkyImp.AssetPath))
						{
							SpawnOrUpdateSkyboxSphere(World, SkyTex, 1.0f, TEXT("HeadlessGeneratedSkybox"));
						}
					}
					else
					{
						Warnings.Add(MakeShared<FJsonValueString>(SkyImp.Error));
					}
				}

				for (const TCHAR* ListField : { TEXT("actors"), TEXT("lights") })
				{
					if (Params->HasField(ListField) && !Params->HasTypedField<EJson::Array>(ListField))
					{
						Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("'%s' must be a JSON array and was ignored."), ListField)));
					}
				}

				const TArray<TSharedPtr<FJsonValue>>* ActorsArr = nullptr;
				if (Params->TryGetArrayField(TEXT("actors"), ActorsArr) && ActorsArr)
				{
					for (const TSharedPtr<FJsonValue>& Val : *ActorsArr)
					{
						const TSharedPtr<FJsonObject> Spec = Val.IsValid() ? Val->AsObject() : nullptr;
						if (!Spec.IsValid())
						{
							continue;
						}

						FString MeshWarn;
						UStaticMesh* StaticMesh = ResolveMeshFromSpec(Spec, bRebuildAssets, MeshWarn);
						if (!MeshWarn.IsEmpty())
						{
							Warnings.Add(MakeShared<FJsonValueString>(MeshWarn));
						}
						if (!StaticMesh)
						{
							continue;
						}

						FVector Location = FVector::ZeroVector;
						FRotator Rotation = FRotator::ZeroRotator;
						FVector Scale = FVector::OneVector;
						ReadVector3(Spec, TEXT("location"), Location);
						ReadRotator(Spec, TEXT("rotation"), Rotation);
						ReadVector3(Spec, TEXT("scale"), Scale);

						FActorSpawnParameters SpawnParams;
						SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

						if (AStaticMeshActor* MeshActor = World->SpawnActor<AStaticMeshActor>(Location, Rotation, SpawnParams))
						{
							UStaticMeshComponent* MeshComp = MeshActor->GetStaticMeshComponent();
							MeshComp->SetMobility(EComponentMobility::Movable);
							MeshComp->SetStaticMesh(StaticMesh);
							MeshActor->SetActorScale3D(Scale);

							bool bEnableCollision = true;
							Spec->TryGetBoolField(TEXT("collision"), bEnableCollision);
							MeshComp->SetCollisionProfileName(bEnableCollision
								? UCollisionProfile::BlockAll_ProfileName
								: UCollisionProfile::NoCollision_ProfileName);

							ApplySurfaceMaterial(MeshActor, MeshComp, Spec);
							ApplyActorTags(MeshActor, Spec);

							FString Label;
							if (Spec->TryGetStringField(TEXT("label"), Label) && !Label.IsEmpty())
							{
								MeshActor->SetActorLabel(Label);
							}
							++SpawnedMeshes;
						}
					}
				}

				const TArray<TSharedPtr<FJsonValue>>* LightsArr = nullptr;
				if (Params->TryGetArrayField(TEXT("lights"), LightsArr) && LightsArr)
				{
					for (const TSharedPtr<FJsonValue>& Val : *LightsArr)
					{
						const TSharedPtr<FJsonObject> Spec = Val.IsValid() ? Val->AsObject() : nullptr;
						if (!Spec.IsValid())
						{
							continue;
						}

						FString LightType = TEXT("Point");
						Spec->TryGetStringField(TEXT("type"), LightType);

						FVector Location(0.0, 0.0, 300.0);
						FRotator Rotation(-45.0, 0.0, 0.0);
						ReadVector3(Spec, TEXT("location"), Location);
						ReadRotator(Spec, TEXT("rotation"), Rotation);

						double Intensity = 5000.0;
						Spec->TryGetNumberField(TEXT("intensity"), Intensity);
						const FLinearColor Color = ReadColor(Spec, TEXT("color"), FLinearColor::White);

						FActorSpawnParameters SpawnParams;
						SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

						AActor* LightActor = nullptr;
						ULightComponent* LightComp = nullptr;
						if (LightType.Equals(TEXT("Directional"), ESearchCase::IgnoreCase))
						{
							ADirectionalLight* Dir = World->SpawnActor<ADirectionalLight>(Location, Rotation, SpawnParams);
							LightActor = Dir;
							LightComp = Dir ? Dir->GetLightComponent() : nullptr;
							if (UDirectionalLightComponent* DirComp = Dir ? Cast<UDirectionalLightComponent>(Dir->GetLightComponent()) : nullptr)
							{
								bool bAtmoSun = false;
								if (Spec->TryGetBoolField(TEXT("atmosphere_sun"), bAtmoSun) && bAtmoSun)
								{
									DirComp->SetAtmosphereSunLight(true);
								}
							}
						}
						else if (LightType.Equals(TEXT("Spot"), ESearchCase::IgnoreCase))
						{
							ASpotLight* Spot = World->SpawnActor<ASpotLight>(Location, Rotation, SpawnParams);
							LightActor = Spot;
							if (Spot && Spot->SpotLightComponent)
							{
								double Radius = 1000.0;
								if (Spec->TryGetNumberField(TEXT("attenuation_radius"), Radius))
								{
									Spot->SpotLightComponent->AttenuationRadius = static_cast<float>(Radius);
								}
								LightComp = Spot->SpotLightComponent;
							}
						}
						else
						{
							APointLight* Point = World->SpawnActor<APointLight>(Location, Rotation, SpawnParams);
							LightActor = Point;
							if (Point && Point->PointLightComponent)
							{
								double Radius = 1000.0;
								if (Spec->TryGetNumberField(TEXT("attenuation_radius"), Radius))
								{
									Point->PointLightComponent->AttenuationRadius = static_cast<float>(Radius);
								}
								LightComp = Point->PointLightComponent;
							}
						}

						if (LightActor && LightComp)
						{
							LightComp->SetMobility(EComponentMobility::Movable);
							LightComp->SetIntensity(static_cast<float>(Intensity));
							LightComp->SetLightColor(Color);

							FString Label;
							if (Spec->TryGetStringField(TEXT("label"), Label) && !Label.IsEmpty())
							{
								LightActor->SetActorLabel(Label);
							}
							++SpawnedLights;
						}
					}
				}

				const TSharedPtr<FJsonObject>* PlayerStartObj = nullptr;
				if (Params->TryGetObjectField(TEXT("player_start"), PlayerStartObj) && PlayerStartObj && PlayerStartObj->IsValid())
				{
					FVector PsLoc(-350.0, 0.0, 140.0);
					FRotator PsRot(0.0, 0.0, 0.0);
					ReadVector3(*PlayerStartObj, TEXT("location"), PsLoc);
					ReadRotator(*PlayerStartObj, TEXT("rotation"), PsRot);
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					if (APlayerStart* Start = World->SpawnActor<APlayerStart>(PsLoc, PsRot, SpawnParams))
					{
						Start->SetActorLabel(TEXT("HeadlessPlayerStart"));
					}
				}

				bool bSpawnSkyAtmosphere = false;
				if (Params->TryGetBoolField(TEXT("sky_atmosphere"), bSpawnSkyAtmosphere) && bSpawnSkyAtmosphere)
				{
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					if (ASkyAtmosphere* Atmo = World->SpawnActor<ASkyAtmosphere>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams))
					{
						Atmo->SetActorLabel(TEXT("HeadlessSkyAtmosphere"));
					}
				}

				const TSharedPtr<FJsonObject>* SkyLightObj = nullptr;
				if (Params->TryGetObjectField(TEXT("sky_light"), SkyLightObj) && SkyLightObj && SkyLightObj->IsValid())
				{
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					if (ASkyLight* Sky = World->SpawnActor<ASkyLight>(FVector(0.0, 0.0, 600.0), FRotator::ZeroRotator, SpawnParams))
					{
						Sky->SetActorLabel(TEXT("HeadlessSkyLight"));
						if (USkyLightComponent* SkyComp = Sky->GetLightComponent())
						{
							double Intensity = 0.5;
							(*SkyLightObj)->TryGetNumberField(TEXT("intensity"), Intensity);
							bool bRealTimeCapture = false;
							(*SkyLightObj)->TryGetBoolField(TEXT("realtime_capture"), bRealTimeCapture);
							SkyComp->SetMobility(EComponentMobility::Movable);
							SkyComp->bRealTimeCapture = bRealTimeCapture;
							SkyComp->SetIntensity(static_cast<float>(Intensity));
							SkyComp->SetLightColor(ReadColor(*SkyLightObj, TEXT("color"), FLinearColor(0.25f, 0.35f, 0.55f)));
							SkyComp->bLowerHemisphereIsBlack = false;
							SkyComp->SetLowerHemisphereColor(FLinearColor(0.02f, 0.025f, 0.04f));
						}
					}
				}

				const TSharedPtr<FJsonObject>* FogObj = nullptr;
				if (Params->TryGetObjectField(TEXT("fog"), FogObj) && FogObj && FogObj->IsValid())
				{
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					if (AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(FVector(0.0, 0.0, 120.0), FRotator::ZeroRotator, SpawnParams))
					{
						Fog->SetActorLabel(TEXT("HeadlessFog"));
						if (UExponentialHeightFogComponent* FogComp = Fog->GetComponent())
						{
							double Density = 0.02;
							(*FogObj)->TryGetNumberField(TEXT("density"), Density);
							FogComp->SetFogDensity(static_cast<float>(Density));
							FogComp->SetFogInscatteringColor(ReadColor(*FogObj, TEXT("color"), FLinearColor(0.04f, 0.06f, 0.14f)));

							double HeightFalloff = 0.2;
							if ((*FogObj)->TryGetNumberField(TEXT("height_falloff"), HeightFalloff))
							{
								FogComp->SetFogHeightFalloff(static_cast<float>(HeightFalloff));
							}

							bool bVolumetric = false;
							if ((*FogObj)->TryGetBoolField(TEXT("volumetric"), bVolumetric) && bVolumetric)
							{
								FogComp->SetVolumetricFog(true);
								FogComp->SetVolumetricFogScatteringDistribution(0.55f);
								FogComp->SetVolumetricFogExtinctionScale(1.25f);
								FogComp->SetVolumetricFogDistance(8000.0f);
							}
						}
					}
				}

				const TSharedPtr<FJsonObject>* PostProcessObj = nullptr;
				if (Params->TryGetObjectField(TEXT("post_process"), PostProcessObj) && PostProcessObj && PostProcessObj->IsValid())
				{
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					if (APostProcessVolume* PPV = World->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams))
					{
						PPV->SetActorLabel(TEXT("HeadlessPostProcess"));
						PPV->bUnbound = true;

						FPostProcessSettings& S = PPV->Settings;
						S.bOverride_DynamicGlobalIlluminationMethod = true;
						S.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::Lumen;
						S.bOverride_ReflectionMethod = true;
						S.ReflectionMethod = EReflectionMethod::Lumen;
						S.bOverride_LumenFinalGatherQuality = true;
						S.LumenFinalGatherQuality = 2.0f;
						S.bOverride_LumenReflectionQuality = true;
						S.LumenReflectionQuality = 2.0f;

						double BloomIntensity = 0.9;
						if ((*PostProcessObj)->TryGetNumberField(TEXT("bloom_intensity"), BloomIntensity))
						{
							S.bOverride_BloomIntensity = true;
							S.BloomIntensity = static_cast<float>(BloomIntensity);
						}

						double Saturation = 1.0;
						if ((*PostProcessObj)->TryGetNumberField(TEXT("saturation"), Saturation))
						{
							S.bOverride_ColorSaturation = true;
							S.ColorSaturation = FVector4(Saturation, Saturation, Saturation, 1.0);
						}

						double Contrast = 1.0;
						if ((*PostProcessObj)->TryGetNumberField(TEXT("contrast"), Contrast))
						{
							S.bOverride_ColorContrast = true;
							S.ColorContrast = FVector4(Contrast, Contrast, Contrast, 1.0);
						}

						double Vignette = 0.4;
						if ((*PostProcessObj)->TryGetNumberField(TEXT("vignette"), Vignette))
						{
							S.bOverride_VignetteIntensity = true;
							S.VignetteIntensity = static_cast<float>(Vignette);
						}

						double ExposureBias = 0.0;
						if ((*PostProcessObj)->TryGetNumberField(TEXT("exposure_bias"), ExposureBias))
						{
							S.bOverride_AutoExposureBias = true;
							S.AutoExposureBias = static_cast<float>(ExposureBias);
							S.bOverride_AutoExposureMinBrightness = true;
							S.AutoExposureMinBrightness = 0.25f;
							S.bOverride_AutoExposureMaxBrightness = true;
							S.AutoExposureMaxBrightness = 1.8f;
						}
					}
				}

				bool bSaved = false;
				FString SavedPath;
				FString SaveMapPath;
				if (Params->TryGetStringField(TEXT("save_map"), SaveMapPath) && !SaveMapPath.IsEmpty())
				{
					FString Filename;
					FString SaveErr;
					if (ResolveMapFilename(SaveMapPath, Filename, SaveErr))
					{
						bSaved = FEditorFileUtils::SaveLevel(World->PersistentLevel, Filename);
						if (bSaved)
						{
							SavedPath = Filename;
						}
						else
						{
							SaveErr = FString::Printf(TEXT("Could not save the level to %s"), *Filename);
						}
					}
					if (!SaveErr.IsEmpty())
					{
						Warnings.Add(MakeShared<FJsonValueString>(SaveErr));
					}
				}

				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetNumberField(TEXT("spawned_meshes"), SpawnedMeshes);
				Out->SetNumberField(TEXT("spawned_lights"), SpawnedLights);
				Out->SetBoolField(TEXT("saved"), bSaved);
				if (!SavedPath.IsEmpty())
				{
					Out->SetStringField(TEXT("saved_path"), SavedPath);
				}
				Out->SetArrayField(TEXT("warnings"), Warnings);
				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 4. headless_import_asset (Headless .glb / .png / .jpg / .fbx -> /Game/...)
		// ---------------------------------------------------------------------
		struct FHeadlessImportAssetTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_import_asset"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Headlessly imports a local .glb (e.g. from fal.ai Hunyuan3D/Trellis/Rodin), .png/.jpg (e.g. fal.ai Flux texture or 360 skybox), or .fbx into /Game/ under -nullrhi, with optional immediate level spawn or skybox application.");
			}

			virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
			{
				FJsonDomBuilder::FObject Props;

				FJsonDomBuilder::FObject FileProp;
				FileProp.Set(TEXT("type"), TEXT("string"));
				FileProp.Set(TEXT("description"), TEXT("Absolute local path to .glb, .png, .jpg, or supported asset file."));
				Props.Set(TEXT("file_path"), FileProp);

				FJsonDomBuilder::FObject DestProp;
				DestProp.Set(TEXT("type"), TEXT("string"));
				DestProp.Set(TEXT("description"), TEXT("Destination UE package folder (default: /Game/Generated)."));
				Props.Set(TEXT("dest_folder"), DestProp);

				FJsonDomBuilder::FObject NameProp;
				NameProp.Set(TEXT("type"), TEXT("string"));
				NameProp.Set(TEXT("description"), TEXT("Optional UE asset name (defaults to sanitized filename)."));
				Props.Set(TEXT("asset_name"), NameProp);

				FJsonDomBuilder::FObject ScaleProp;
				ScaleProp.Set(TEXT("type"), TEXT("number"));
				ScaleProp.Set(TEXT("description"), TEXT("Optional uniform scale multiplier for GLB meters->cm conversion (default: 1.0)."));
				Props.Set(TEXT("import_scale"), ScaleProp);

				FJsonDomBuilder::FObject CollProp;
				CollProp.Set(TEXT("type"), TEXT("boolean"));
				CollProp.Set(TEXT("description"), TEXT("Build per-poly collision on imported StaticMesh (default: true)."));
				Props.Set(TEXT("collision"), CollProp);

				FJsonDomBuilder::FObject SpawnProp;
				SpawnProp.Set(TEXT("type"), TEXT("string"));
				SpawnProp.Set(TEXT("description"), TEXT("Optional actor label to immediately spawn/update the imported StaticMesh in the active level."));
				Props.Set(TEXT("spawn_label"), SpawnProp);

				FJsonDomBuilder::FObject SkyProp;
				SkyProp.Set(TEXT("type"), TEXT("boolean"));
				SkyProp.Set(TEXT("description"), TEXT("If true and importing an image, applies it as an unlit 360-deg skybox sphere in the active world."));
				Props.Set(TEXT("apply_as_skybox"), SkyProp);

				AddSchemaProperty(Props, TEXT("exposure"), TEXT("number"), TEXT("Skybox brightness multiplier (default: 1.0)."));
				AddTransformProperties(Props);

				FJsonDomBuilder::FObject Schema;
				Schema.Set(TEXT("type"), TEXT("object"));
				Schema.Set(TEXT("properties"), Props);
				Schema.Set(TEXT("required"), RequiredField(TEXT("file_path")));
				return Schema.AsJsonObject().ToSharedPtr();
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				if (!Params.IsValid())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected JSON parameters."));
				}

				FString FilePath;
				if (!Params->TryGetStringField(TEXT("file_path"), FilePath) || FilePath.IsEmpty())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing required 'file_path' parameter."));
				}

				FString DestFolder = TEXT("/Game/Generated");
				Params->TryGetStringField(TEXT("dest_folder"), DestFolder);
				FString AssetName;
				Params->TryGetStringField(TEXT("asset_name"), AssetName);
				double ImportScale = 1.0;
				Params->TryGetNumberField(TEXT("import_scale"), ImportScale);
				bool bCollision = true;
				Params->TryGetBoolField(TEXT("collision"), bCollision);

				const FImportedAssetResult Imp = ImportExternalAsset(
					FilePath,
					DestFolder,
					AssetName,
					static_cast<float>(ImportScale),
					bCollision);

				if (!Imp.bSuccess)
				{
					return UE::ModelContextProtocol::MakeErrorResult(Imp.Error);
				}

				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetBoolField(TEXT("imported"), true);
				Out->SetStringField(TEXT("asset_path"), Imp.AssetPath);
				Out->SetStringField(TEXT("asset_type"), Imp.AssetType);
				if (!Imp.TextureAssetPath.IsEmpty())
				{
					Out->SetStringField(TEXT("texture_asset_path"), Imp.TextureAssetPath);
				}
				if (Imp.VertexCount > 0)
				{
					Out->SetNumberField(TEXT("vertices"), Imp.VertexCount);
					Out->SetNumberField(TEXT("triangles"), Imp.TriangleCount);
				}
				if (!Imp.Warning.IsEmpty())
				{
					Out->SetStringField(TEXT("warning"), Imp.Warning);
				}

				UWorld* World = GetActiveEditorWorld();

				// Optional immediate spawn for StaticMesh imports
				FString SpawnLabel;
				if (World && Imp.AssetType == TEXT("StaticMesh") && Params->TryGetStringField(TEXT("spawn_label"), SpawnLabel) && !SpawnLabel.IsEmpty())
				{
					if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Imp.AssetPath))
					{
						FVector Loc = FVector::ZeroVector;
						FRotator Rot = FRotator::ZeroRotator;
						FVector Scl = FVector::OneVector;
						ReadVector3(Params, TEXT("location"), Loc);
						ReadRotator(Params, TEXT("rotation"), Rot);
						ReadVector3(Params, TEXT("scale"), Scl);

						AStaticMeshActor* Actor = Cast<AStaticMeshActor>(FindActorByLabel(World, SpawnLabel));
						if (!Actor)
						{
							FActorSpawnParameters SpawnParams;
							SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
							Actor = World->SpawnActor<AStaticMeshActor>(Loc, Rot, SpawnParams);
						}
						if (Actor)
						{
							Actor->SetActorLocationAndRotation(Loc, Rot);
							Actor->SetActorScale3D(Scl);
							Actor->SetActorLabel(SpawnLabel);
							UStaticMeshComponent* Comp = Actor->GetStaticMeshComponent();
							Comp->SetMobility(EComponentMobility::Movable);
							Comp->SetStaticMesh(Mesh);
							Comp->SetCollisionProfileName(bCollision
								? UCollisionProfile::BlockAll_ProfileName
								: UCollisionProfile::NoCollision_ProfileName);
							ApplyActorTags(Actor, Params);
							Out->SetStringField(TEXT("spawned_actor"), SpawnLabel);
						}
					}
				}

				// Optional skybox application for Texture2D imports
				bool bApplySkybox = false;
				if (World && Imp.AssetType == TEXT("Texture2D") && Params->TryGetBoolField(TEXT("apply_as_skybox"), bApplySkybox) && bApplySkybox)
				{
					if (UTexture2D* SkyTex = LoadObject<UTexture2D>(nullptr, *Imp.AssetPath))
					{
						double Exposure = 1.0;
						Params->TryGetNumberField(TEXT("exposure"), Exposure);
						FString SkyLabel = TEXT("HeadlessGeneratedSkybox");
						Params->TryGetStringField(TEXT("spawn_label"), SkyLabel);
						if (SpawnOrUpdateSkyboxSphere(World, SkyTex, static_cast<float>(Exposure), SkyLabel))
						{
							Out->SetStringField(TEXT("skybox_actor"), SkyLabel);
						}
					}
				}

				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 5. headless_upsert_actor (Incremental Agentic Editing by Label)
		// ---------------------------------------------------------------------
		struct FHeadlessUpsertActorTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_upsert_actor"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Surgically adds or updates a single actor by label in the active world (transform, mesh/procedural/GLB source_file, PBR/emissive/texture material, collision, tags) without resetting the level.");
			}

			virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
			{
				FJsonDomBuilder::FObject Props;

				FJsonDomBuilder::FObject LabelProp;
				LabelProp.Set(TEXT("type"), TEXT("string"));
				LabelProp.Set(TEXT("description"), TEXT("Unique actor label to update if present, or spawn if new."));
				Props.Set(TEXT("label"), LabelProp);

				FJsonDomBuilder::FObject MeshProp;
				MeshProp.Set(TEXT("type"), TEXT("string"));
				MeshProp.Set(TEXT("description"), TEXT("Optional mesh name (Cube, Sphere, PortalRing, /Game/... asset path)."));
				Props.Set(TEXT("shape_or_mesh"), MeshProp);

				FJsonDomBuilder::FObject SrcProp;
				SrcProp.Set(TEXT("type"), TEXT("string"));
				SrcProp.Set(TEXT("description"), TEXT("Optional local .glb file path to auto-import and assign."));
				Props.Set(TEXT("source_file"), SrcProp);

				AddTransformProperties(Props);
				AddSchemaArray(Props, TEXT("color"), TEXT("number"), TEXT("Base color as linear [r, g, b]."));
				AddSchemaArray(Props, TEXT("emissive"), TEXT("number"), TEXT("Emissive color as linear [r, g, b]; above 1 glows."));
				AddSchemaProperty(Props, TEXT("metallic"), TEXT("number"), TEXT("0 to 1."));
				AddSchemaProperty(Props, TEXT("roughness"), TEXT("number"), TEXT("0 to 1."));
				AddSchemaProperty(Props, TEXT("noise_strength"), TEXT("number"), TEXT("Strength of the procedural surface noise (not used with a texture)."));
				AddSchemaProperty(Props, TEXT("texture"), TEXT("string"), TEXT("Optional /Game/... Texture2D path used as base color."));
				AddSchemaProperty(Props, TEXT("collision"), TEXT("boolean"), TEXT("Block everything (true, default for new actors) or no collision."));

				FJsonDomBuilder::FObject Schema;
				Schema.Set(TEXT("type"), TEXT("object"));
				Schema.Set(TEXT("properties"), Props);
				Schema.Set(TEXT("required"), RequiredField(TEXT("label")));
				return Schema.AsJsonObject().ToSharedPtr();
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				UWorld* World = GetActiveEditorWorld();
				if (!World || !Params.IsValid())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Active world or JSON params unavailable."));
				}

				FString Label;
				if (!Params->TryGetStringField(TEXT("label"), Label) || Label.IsEmpty())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing required 'label' field."));
				}

				AActor* Existing = FindActorByLabel(World, Label);
				AStaticMeshActor* MeshActor = Cast<AStaticMeshActor>(Existing);
				bool bCreated = false;

				if (!Existing)
				{
					FVector Loc = FVector::ZeroVector;
					FRotator Rot = FRotator::ZeroRotator;
					ReadVector3(Params, TEXT("location"), Loc);
					ReadRotator(Params, TEXT("rotation"), Rot);

					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					MeshActor = World->SpawnActor<AStaticMeshActor>(Loc, Rot, SpawnParams);
					if (!MeshActor)
					{
						return UE::ModelContextProtocol::MakeErrorResult(TEXT("Failed to spawn StaticMeshActor."));
					}
					MeshActor->SetActorLabel(Label);
					Existing = MeshActor;
					bCreated = true;
				}
				else
				{
					FVector Loc = Existing->GetActorLocation();
					FRotator Rot = Existing->GetActorRotation();
					const bool bMove = ReadVector3(Params, TEXT("location"), Loc);
					const bool bRot = ReadRotator(Params, TEXT("rotation"), Rot);
					if (bMove || bRot)
					{
						Existing->SetActorLocationAndRotation(Loc, Rot);
					}
				}

				FVector Scale;
				if (ReadVector3(Params, TEXT("scale"), Scale))
				{
					Existing->SetActorScale3D(Scale);
				}

				ApplyActorTags(Existing, Params);

				FString MeshWarn;
				if (MeshActor)
				{
					UStaticMeshComponent* Comp = MeshActor->GetStaticMeshComponent();
					Comp->SetMobility(EComponentMobility::Movable);

					if (bCreated || Params->HasField(TEXT("shape_or_mesh")) || Params->HasField(TEXT("source_file")))
					{
						if (UStaticMesh* Mesh = ResolveMeshFromSpec(Params, /*bRebuildAssets=*/false, MeshWarn))
						{
							Comp->SetStaticMesh(Mesh);
						}
					}

					bool bCollision = true;
					if (Params->TryGetBoolField(TEXT("collision"), bCollision))
					{
						Comp->SetCollisionProfileName(bCollision
							? UCollisionProfile::BlockAll_ProfileName
							: UCollisionProfile::NoCollision_ProfileName);
					}
					else if (bCreated)
					{
						Comp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
					}

					ApplySurfaceMaterial(MeshActor, Comp, Params);
				}
				else
				{
					for (const TCHAR* MeshField : { TEXT("shape_or_mesh"), TEXT("source_file"), TEXT("collision"), TEXT("color"), TEXT("emissive"), TEXT("metallic"), TEXT("roughness"), TEXT("noise_strength"), TEXT("texture") })
					{
						if (Params->HasField(MeshField))
						{
							MeshWarn = FString::Printf(TEXT("'%s' is a %s, not a StaticMeshActor: mesh, material and collision fields were ignored."), *Label, *Existing->GetClass()->GetName());
							break;
						}
					}
				}

				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetStringField(TEXT("action"), bCreated ? TEXT("created") : TEXT("updated"));
				Out->SetStringField(TEXT("label"), Label);
				Out->SetArrayField(TEXT("location"), MakeVectorJson(Existing->GetActorLocation()));
				if (!MeshWarn.IsEmpty())
				{
					Out->SetStringField(TEXT("warning"), MeshWarn);
				}
				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 6. headless_delete_actor
		// ---------------------------------------------------------------------
		struct FHeadlessDeleteActorTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_delete_actor"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Deletes an actor by its label in the active world.");
			}

			virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
			{
				FJsonDomBuilder::FObject Props;
				FJsonDomBuilder::FObject LabelProp;
				LabelProp.Set(TEXT("type"), TEXT("string"));
				LabelProp.Set(TEXT("description"), TEXT("Actor label to delete."));
				Props.Set(TEXT("label"), LabelProp);

				FJsonDomBuilder::FObject Schema;
				Schema.Set(TEXT("type"), TEXT("object"));
				Schema.Set(TEXT("properties"), Props);
				Schema.Set(TEXT("required"), RequiredField(TEXT("label")));
				return Schema.AsJsonObject().ToSharedPtr();
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				UWorld* World = GetActiveEditorWorld();
				FString Label;
				if (!World || !Params.IsValid() || !Params->TryGetStringField(TEXT("label"), Label) || Label.IsEmpty())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing required 'label' field."));
				}

				AActor* Target = FindActorByLabel(World, Label);
				if (!Target)
				{
					return UE::ModelContextProtocol::MakeErrorResult(FString::Printf(TEXT("Actor not found: %s"), *Label));
				}

				const bool bDestroyed = World->EditorDestroyActor(Target, /*bShouldModifyLevel=*/true);
				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetBoolField(TEXT("deleted"), bDestroyed);
				Out->SetStringField(TEXT("label"), Label);
				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 7. headless_set_game_mode
		// ---------------------------------------------------------------------
		struct FHeadlessSetGameModeTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_set_game_mode"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Sets the active level's WorldSettings DefaultGameMode override (e.g. /Script/HeadlessDemo.HeadlessDemoGameMode).");
			}

			virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
			{
				FJsonDomBuilder::FObject Props;
				FJsonDomBuilder::FObject GmProp;
				GmProp.Set(TEXT("type"), TEXT("string"));
				GmProp.Set(TEXT("description"), TEXT("Full UE class path of the GameModeBase subclass."));
				Props.Set(TEXT("game_mode"), GmProp);

				FJsonDomBuilder::FObject Schema;
				Schema.Set(TEXT("type"), TEXT("object"));
				Schema.Set(TEXT("properties"), Props);
				Schema.Set(TEXT("required"), RequiredField(TEXT("game_mode")));
				return Schema.AsJsonObject().ToSharedPtr();
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				UWorld* World = GetActiveEditorWorld();
				FString GmPath;
				if (!World || !Params.IsValid() || !Params->TryGetStringField(TEXT("game_mode"), GmPath) || GmPath.IsEmpty())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing required 'game_mode' field."));
				}

				FString Err;
				if (!ApplyGameModeOverride(World, GmPath, Err))
				{
					return UE::ModelContextProtocol::MakeErrorResult(Err);
				}

				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetBoolField(TEXT("updated"), true);
				Out->SetStringField(TEXT("game_mode"), GmPath);
				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 8. headless_save_map
		// ---------------------------------------------------------------------
		struct FHeadlessSaveMapTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_save_map"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Saves the active editor level to the specified UE package path (e.g. /Game/Maps/NeonArena).");
			}

			virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
			{
				FJsonDomBuilder::FObject Props;
				FJsonDomBuilder::FObject PathProp;
				PathProp.Set(TEXT("type"), TEXT("string"));
				PathProp.Set(TEXT("description"), TEXT("Target map package path (e.g. /Game/Maps/NeonArena)."));
				Props.Set(TEXT("map_path"), PathProp);

				FJsonDomBuilder::FObject Schema;
				Schema.Set(TEXT("type"), TEXT("object"));
				Schema.Set(TEXT("properties"), Props);
				Schema.Set(TEXT("required"), RequiredField(TEXT("map_path")));
				return Schema.AsJsonObject().ToSharedPtr();
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				UWorld* World = GetActiveEditorWorld();
				FString MapPath;
				if (!World || !Params.IsValid() || !Params->TryGetStringField(TEXT("map_path"), MapPath) || MapPath.IsEmpty())
				{
					return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing required 'map_path' field."));
				}

				FString Filename;
				FString PathErr;
				if (!ResolveMapFilename(MapPath, Filename, PathErr))
				{
					return UE::ModelContextProtocol::MakeErrorResult(PathErr);
				}

				if (!FEditorFileUtils::SaveLevel(World->PersistentLevel, Filename))
				{
					return UE::ModelContextProtocol::MakeErrorResult(FString::Printf(TEXT("Could not save the level to %s"), *Filename));
				}

				TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
				Out->SetBoolField(TEXT("saved"), true);
				Out->SetStringField(TEXT("map_path"), MapPath);
				Out->SetStringField(TEXT("saved_path"), Filename);
				return UE::ModelContextProtocol::MakeTextResult(SerializeJson(Out));
			}
		};

		// ---------------------------------------------------------------------
		// 9. headless_shutdown
		// ---------------------------------------------------------------------
		struct FHeadlessShutdownTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_shutdown"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Gracefully stops the ue5-headless-mcp daemon process.");
			}

			virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override
			{
				RequestEngineExit(TEXT("Requested via headless_shutdown MCP tool"));
				return UE::ModelContextProtocol::MakeTextResult(TEXT("{\"status\":\"shutting_down\"}"));
			}
		};
	}

	TArray<TSharedRef<IModelContextProtocolTool>> CreateHeadlessTools()
	{
		return {
			MakeShared<FHeadlessStatusTool>(),
			MakeShared<FHeadlessInspectSceneTool>(),
			MakeShared<FHeadlessApplySceneTool>(),
			MakeShared<FHeadlessImportAssetTool>(),
			MakeShared<FHeadlessUpsertActorTool>(),
			MakeShared<FHeadlessDeleteActorTool>(),
			MakeShared<FHeadlessSetGameModeTool>(),
			MakeShared<FHeadlessSaveMapTool>(),
			MakeShared<FHeadlessShutdownTool>()
		};
	}
}
