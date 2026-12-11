#include "UnrealHeadlessMCPTools.h"
#include "UnrealHeadlessMCPModule.h"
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
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/EngineVersion.h"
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
				OutVec.X = (*Arr)[0]->AsNumber();
				OutVec.Y = (*Arr)[1]->AsNumber();
				OutVec.Z = (*Arr)[2]->AsNumber();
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

		TArray<TSharedPtr<FJsonValue>> MakeVectorJson(const FVector& V)
		{
			return {
				MakeShared<FJsonValueNumber>(V.X),
				MakeShared<FJsonValueNumber>(V.Y),
				MakeShared<FJsonValueNumber>(V.Z)
			};
		}

		// ---------------------------------------------------------------------
		// 1. headless_status
		// ---------------------------------------------------------------------
		struct FHeadlessStatusTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_status"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Returns runtime status of the Unreal-Headless-MCP daemon: fork disclosure, UE version, RHI mode, RAM usage, uptime, active world, and MCP tool count.");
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
				return TEXT("Exports all actors in the active Unreal world (label, class, transform, bounds, mesh, light intensity/color) as clean diffable JSON.");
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
				return TEXT("Declaratively builds or updates an Unreal Engine 5.9 scene from a JSON spec containing meshes/primitives, lights (Directional/Point/Spot), optional reset, and optional .umap save path.");
			}

			virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override
			{
				FJsonDomBuilder::FObject Props;

				FJsonDomBuilder::FObject ClearProp;
				ClearProp.Set(TEXT("type"), TEXT("boolean"));
				ClearProp.Set(TEXT("description"), TEXT("If true, creates a fresh blank map before spawning actors."));
				Props.Set(TEXT("clear_existing"), ClearProp);

				FJsonDomBuilder::FObject ActorsProp;
				ActorsProp.Set(TEXT("type"), TEXT("array"));
				ActorsProp.Set(TEXT("description"), TEXT("List of mesh/primitive actors: {label, shape_or_mesh, location:[x,y,z], rotation:[p,y,r], scale:[x,y,z]}"));
				Props.Set(TEXT("actors"), ActorsProp);

				FJsonDomBuilder::FObject LightsProp;
				LightsProp.Set(TEXT("type"), TEXT("array"));
				LightsProp.Set(TEXT("description"), TEXT("List of lights: {label, type:'Directional'|'Point'|'Spot', location:[x,y,z], rotation:[p,y,r], intensity, color:[r,g,b], attenuation_radius}"));
				Props.Set(TEXT("lights"), LightsProp);

				FJsonDomBuilder::FObject SaveProp;
				SaveProp.Set(TEXT("type"), TEXT("string"));
				SaveProp.Set(TEXT("description"), TEXT("Optional package path (e.g. /Game/Maps/GeneratedScene) to save the resulting .umap."));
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

						FString ShapeOrMesh = TEXT("Cube");
						Spec->TryGetStringField(TEXT("shape_or_mesh"), ShapeOrMesh);

						UStaticMesh* StaticMesh = GetOrCreateProceduralMesh(ShapeOrMesh, bRebuildAssets);
						if (!StaticMesh)
						{
							const FString MeshPath = ResolvePrimitiveMeshPath(ShapeOrMesh);
							StaticMesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
							if (!StaticMesh)
							{
								Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("Could not load mesh: %s"), *MeshPath)));
								continue;
							}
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

							// Apply persistent PBR + HDR Emissive material instance when any surface prop is provided
							FVector ColorVec = FVector::ZeroVector;
							FVector EmissiveVec = FVector::ZeroVector;
							double MetallicVal = 0.0;
							double RoughnessVal = 0.65;
							double NoiseStrengthVal = 0.35;
							const bool bHasColor = ReadVector3(Spec, TEXT("color"), ColorVec);
							const bool bHasEmissive = ReadVector3(Spec, TEXT("emissive"), EmissiveVec);
							const bool bHasMetallic = Spec->TryGetNumberField(TEXT("metallic"), MetallicVal);
							const bool bHasRoughness = Spec->TryGetNumberField(TEXT("roughness"), RoughnessVal);
							const bool bHasNoiseStrength = Spec->TryGetNumberField(TEXT("noise_strength"), NoiseStrengthVal);

							if (bHasColor || bHasEmissive || bHasMetallic || bHasRoughness || bHasNoiseStrength)
							{
								if (UMaterial* MasterMat = GetOrCreateHeadlessPBRMaterial())
								{
									UMaterialInstanceConstant* MIC = NewObject<UMaterialInstanceConstant>(MeshActor);
									MIC->SetParentEditorOnly(MasterMat);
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
									if (bHasNoiseStrength)
									{
										MIC->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("NoiseStrength")), static_cast<float>(NoiseStrengthVal));
									}
									MIC->PostEditChange();
									MeshComp->SetMaterial(0, MIC);
								}
							}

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

				// Optional PlayerStart for immediate -game walkthroughs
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

				// Optional SkyAtmosphere for realistic twilight/horizon scattering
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

				// Optional SkyLight so shadows have ambient fill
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

				// Optional ExponentialHeightFog (with optional Volumetric Fog)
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

				// Optional Unbound PostProcessVolume for Lumen GI/Reflections, Bloom, Filmic Contrast, and Monochrome Grade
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
					if (FPackageName::TryConvertLongPackageNameToFilename(SaveMapPath, Filename, FPackageName::GetMapPackageExtension()))
					{
						bSaved = FEditorFileUtils::SaveLevel(World->PersistentLevel, Filename);
						SavedPath = Filename;
					}
					else
					{
						Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("Invalid save_map package path: %s"), *SaveMapPath)));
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
		// 4. headless_shutdown
		// ---------------------------------------------------------------------
		struct FHeadlessShutdownTool final : IModelContextProtocolTool
		{
			virtual FString GetName() const override { return TEXT("headless_shutdown"); }

			virtual FString GetDescription() const override
			{
				return TEXT("Gracefully stops the Unreal-Headless-MCP daemon process.");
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
			MakeShared<FHeadlessShutdownTool>()
		};
	}
}
