#include "UnrealHeadlessMCPTools.h"
#include "UnrealHeadlessMCPModule.h"

#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolTool.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolToolResults.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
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
						const FString MeshPath = ResolvePrimitiveMeshPath(ShapeOrMesh);

						UStaticMesh* StaticMesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
						if (!StaticMesh)
						{
							Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("Could not load mesh: %s"), *MeshPath)));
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

							// Apply persistent per-actor color material (serializes cleanly into saved .umap)
							FVector ColorVec = FVector::ZeroVector;
							if (ReadVector3(Spec, TEXT("color"), ColorVec))
							{
								if (UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
								{
									UMaterialInstanceConstant* MIC = NewObject<UMaterialInstanceConstant>(MeshActor);
									MIC->SetParentEditorOnly(BaseMat);
									MIC->SetVectorParameterValueEditorOnly(
										FMaterialParameterInfo(TEXT("Color")),
										FLinearColor(static_cast<float>(ColorVec.X), static_cast<float>(ColorVec.Y), static_cast<float>(ColorVec.Z), 1.0f));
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
							SkyComp->SetMobility(EComponentMobility::Movable);
							SkyComp->SetIntensity(static_cast<float>(Intensity));
							SkyComp->SetLightColor(ReadColor(*SkyLightObj, TEXT("color"), FLinearColor(0.25f, 0.35f, 0.55f)));
							SkyComp->bLowerHemisphereIsBlack = false;
							SkyComp->SetLowerHemisphereColor(FLinearColor(0.03f, 0.04f, 0.08f));
						}
					}
				}

				// Optional ExponentialHeightFog for atmospheric mood
				const TSharedPtr<FJsonObject>* FogObj = nullptr;
				if (Params->TryGetObjectField(TEXT("fog"), FogObj) && FogObj && FogObj->IsValid())
				{
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					if (AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(FVector(0.0, 0.0, 100.0), FRotator::ZeroRotator, SpawnParams))
					{
						Fog->SetActorLabel(TEXT("HeadlessFog"));
						if (UExponentialHeightFogComponent* FogComp = Fog->GetComponent())
						{
							double Density = 0.02;
							(*FogObj)->TryGetNumberField(TEXT("density"), Density);
							FogComp->SetFogDensity(static_cast<float>(Density));
							FogComp->SetFogInscatteringColor(ReadColor(*FogObj, TEXT("color"), FLinearColor(0.04f, 0.06f, 0.14f)));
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
