#include "HeadlessProceduralBuilder.h"

#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"

namespace UE::UnrealHeadlessMCP
{
	namespace
	{
		struct FTriBuilder
		{
			TArray<FVector3f> Positions;
			TArray<FIntVector> Triangles;

			int32 AddVert(const FVector3f& P)
			{
				return Positions.Add(P);
			}

			void AddTri(const FVector3f& A, const FVector3f& B, const FVector3f& C)
			{
				const int32 I0 = Positions.Add(A);
				const int32 I1 = Positions.Add(B);
				const int32 I2 = Positions.Add(C);
				Triangles.Add(FIntVector(I0, I1, I2));
			}

			void AddQuad(const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D)
			{
				AddTri(A, B, C);
				AddTri(A, C, D);
			}
		};

		float HashNoise3(float X, float Y, float Z, int32 Seed)
		{
			const float S = static_cast<float>(Seed) * 19.19f;
			float V = FMath::Sin(X * 0.011f + S) * FMath::Cos(Y * 0.013f - S * 0.5f) * 0.5f
				+ FMath::Sin((X * 0.029f + Z * 0.023f) + S * 1.7f) * 0.28f
				+ FMath::Cos((Y * 0.047f - X * 0.037f) + Z * 0.031f) * 0.14f
				+ FMath::Sin(X * 0.091f + Y * 0.083f + Z * 0.071f + S) * 0.08f;
			return V;
		}

		bool SaveAssetPackage(UPackage* Package, UObject* Asset)
		{
			if (!Package || !Asset)
			{
				return false;
			}
			Package->MarkPackageDirty();
			FString PackageFilename;
			if (!FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), PackageFilename, FPackageName::GetAssetPackageExtension()))
			{
				return false;
			}
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.SaveFlags = SAVE_NoError;
			return UPackage::SavePackage(Package, Asset, *PackageFilename, SaveArgs);
		}

		UStaticMesh* BuildAndSaveStaticMesh(const FString& PackagePath, const FString& AssetName, const FTriBuilder& Builder, bool bSmoothNormals)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Package->FullyLoad();

			UStaticMesh* StaticMesh = NewObject<UStaticMesh>(Package, *AssetName, RF_Public | RF_Standalone);
			StaticMesh->GetStaticMaterials().Add(FStaticMaterial(GetOrCreateHeadlessPBRMaterial(), FName(TEXT("MainMaterial"))));

			FMeshDescription MeshDesc;
			FStaticMeshAttributes Attrs(MeshDesc);
			Attrs.Register();

			const int32 NumVerts = Builder.Positions.Num();
			const int32 NumTris = Builder.Triangles.Num();
			MeshDesc.ReserveNewVertices(NumVerts);
			MeshDesc.ReserveNewVertexInstances(NumTris * 3);
			MeshDesc.ReserveNewPolygons(NumTris);

			const FPolygonGroupID PolyGroup = MeshDesc.CreatePolygonGroup();
			Attrs.GetPolygonGroupMaterialSlotNames()[PolyGroup] = FName(TEXT("MainMaterial"));

			TArray<FVertexID> VertexIDs;
			VertexIDs.SetNumUninitialized(NumVerts);
			TVertexAttributesRef<FVector3f> VertexPositions = Attrs.GetVertexPositions();
			for (int32 i = 0; i < NumVerts; ++i)
			{
				const FVertexID VID = MeshDesc.CreateVertex();
				VertexIDs[i] = VID;
				VertexPositions[VID] = Builder.Positions[i];
			}

			// Compute smooth vertex normals if requested
			TArray<FVector3f> SmoothNormals;
			if (bSmoothNormals)
			{
				SmoothNormals.Init(FVector3f::ZeroVector, NumVerts);
				for (const FIntVector& T : Builder.Triangles)
				{
					const FVector3f N = FVector3f::CrossProduct(
						Builder.Positions[T.Z] - Builder.Positions[T.X],
						Builder.Positions[T.Y] - Builder.Positions[T.X]);
					SmoothNormals[T.X] += N;
					SmoothNormals[T.Y] += N;
					SmoothNormals[T.Z] += N;
				}
				for (FVector3f& N : SmoothNormals)
				{
					N = N.GetSafeNormal(1e-6f, FVector3f::UpVector);
				}
			}

			TVertexInstanceAttributesRef<FVector3f> Normals = Attrs.GetVertexInstanceNormals();
			TVertexInstanceAttributesRef<FVector2f> UVs = Attrs.GetVertexInstanceUVs();
			UVs.SetNumChannels(1);

			for (const FIntVector& T : Builder.Triangles)
			{
				const FVector3f& P0 = Builder.Positions[T.X];
				const FVector3f& P1 = Builder.Positions[T.Y];
				const FVector3f& P2 = Builder.Positions[T.Z];
				const FVector3f FaceN = FVector3f::CrossProduct(P2 - P0, P1 - P0).GetSafeNormal(1e-6f, FVector3f::UpVector);

				TArray<FVertexInstanceID> TriInstances;
				TriInstances.Reserve(3);
				const int32 Idx[3] = { T.X, T.Y, T.Z };
				for (int32 c = 0; c < 3; ++c)
				{
					const FVertexInstanceID VI = MeshDesc.CreateVertexInstance(VertexIDs[Idx[c]]);
					Normals[VI] = bSmoothNormals ? SmoothNormals[Idx[c]] : FaceN;
					const FVector3f& P = Builder.Positions[Idx[c]];
					UVs.Set(VI, 0, FVector2f((P.X + P.Y) * 0.002f, P.Z * 0.002f));
					TriInstances.Add(VI);
				}
				MeshDesc.CreateTriangle(PolyGroup, TriInstances);
			}

			UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
			BuildParams.bBuildSimpleCollision = false;
			BuildParams.bFastBuild = true;
			StaticMesh->BuildFromMeshDescriptions({ &MeshDesc }, BuildParams);

			// Enable Distance Field generation for high-end Software Lumen GI & Reflections
			StaticMesh->bGenerateMeshDistanceField = true;
			StaticMesh->PostEditChange();
			SaveAssetPackage(Package, StaticMesh);
			return StaticMesh;
		}

		void BuildOctahedron(FTriBuilder& Out)
		{
			// Sharp monumental octahedron (total height ~260cm, width ~190cm)
			const float W = 95.0f;
			const float H = 135.0f;
			const FVector3f Top(0.0f, 0.0f, H);
			const FVector3f Bot(0.0f, 0.0f, -H);
			const FVector3f PX(W, 0.0f, 0.0f);
			const FVector3f NX(-W, 0.0f, 0.0f);
			const FVector3f PY(0.0f, W, 0.0f);
			const FVector3f NY(0.0f, -W, 0.0f);

			// Upper 4 faces (outward winding)
			Out.AddTri(Top, PY, PX);
			Out.AddTri(Top, NX, PY);
			Out.AddTri(Top, NY, NX);
			Out.AddTri(Top, PX, NY);
			// Lower 4 faces
			Out.AddTri(Bot, PX, PY);
			Out.AddTri(Bot, PY, NX);
			Out.AddTri(Bot, NX, NY);
			Out.AddTri(Bot, NY, PX);
		}

		void BuildRingProfile(FTriBuilder& Out, int32 Segments, const TArray<FVector2f>& Profile, float StartDeg, float EndDeg)
		{
			// Ring stands upright in the Y-Z plane (normal along X)
			const int32 PCount = Profile.Num();
			auto EvalRingPt = [](float AngleRad, float Radial, float AxialX) -> FVector3f
			{
				return FVector3f(AxialX, FMath::Cos(AngleRad) * Radial, FMath::Sin(AngleRad) * Radial);
			};

			for (int32 s = 0; s < Segments; ++s)
			{
				const float T0 = static_cast<float>(s) / static_cast<float>(Segments);
				const float T1 = static_cast<float>(s + 1) / static_cast<float>(Segments);
				const float A0 = FMath::DegreesToRadians(FMath::Lerp(StartDeg, EndDeg, T0));
				const float A1 = FMath::DegreesToRadians(FMath::Lerp(StartDeg, EndDeg, T1));

				for (int32 p = 0; p < PCount; ++p)
				{
					const FVector2f& Pr0 = Profile[p];
					const FVector2f& Pr1 = Profile[(p + 1) % PCount];

					const FVector3f V00 = EvalRingPt(A0, Pr0.X, Pr0.Y);
					const FVector3f V01 = EvalRingPt(A0, Pr1.X, Pr1.Y);
					const FVector3f V11 = EvalRingPt(A1, Pr1.X, Pr1.Y);
					const FVector3f V10 = EvalRingPt(A1, Pr0.X, Pr0.Y);
					Out.AddQuad(V00, V10, V11, V01);
				}
			}
		}

		void BuildPortalRing(FTriBuilder& Out)
		{
			// Monumental dark brushed-metal circular ring (Outer R=340cm, Inner R=260cm, Depth=120cm) with chamfered edges
			const float RIn = 258.0f;
			const float ROut = 342.0f;
			const float D = 58.0f;
			const float Ch = 10.0f;
			const TArray<FVector2f> Profile = {
				FVector2f(RIn + Ch, -D),
				FVector2f(ROut - Ch, -D),
				FVector2f(ROut, -D + Ch),
				FVector2f(ROut, D - Ch),
				FVector2f(ROut - Ch, D),
				FVector2f(RIn + Ch, D),
				FVector2f(RIn, D - Ch),
				FVector2f(RIn, -D + Ch)
			};
			BuildRingProfile(Out, 96, Profile, -68.0f, 248.0f);
		}

		void BuildGlowRing(FTriBuilder& Out)
		{
			// Crisp glowing luminous halo strip inlaid along the front & back bevel of the portal ring
			const float R = 326.0f;
			const float HalfW = 6.5f;
			const float XFront = -60.5f;
			const TArray<FVector2f> FrontStrip = {
				FVector2f(R - HalfW, XFront - 3.0f),
				FVector2f(R + HalfW, XFront - 3.0f),
				FVector2f(R + HalfW, XFront + 4.0f),
				FVector2f(R - HalfW, XFront + 4.0f)
			};
			BuildRingProfile(Out, 96, FrontStrip, -62.0f, 242.0f);

			const float XBack = 60.5f;
			const TArray<FVector2f> BackStrip = {
				FVector2f(R - HalfW, XBack - 4.0f),
				FVector2f(R + HalfW, XBack - 4.0f),
				FVector2f(R + HalfW, XBack + 3.0f),
				FVector2f(R - HalfW, XBack + 3.0f)
			};
			BuildRingProfile(Out, 96, BackStrip, -62.0f, 242.0f);
		}

		void BuildCylinderTier(FTriBuilder& Out, float Radius, float Z0, float Z1, int32 Segs)
		{
			const FVector3f CenterTop(0.0f, 0.0f, Z1);
			const FVector3f CenterBot(0.0f, 0.0f, Z0);
			for (int32 i = 0; i < Segs; ++i)
			{
				const float A0 = (2.0f * PI * i) / Segs;
				const float A1 = (2.0f * PI * (i + 1)) / Segs;
				const FVector3f B0(FMath::Cos(A0) * Radius, FMath::Sin(A0) * Radius, Z0);
				const FVector3f B1(FMath::Cos(A1) * Radius, FMath::Sin(A1) * Radius, Z0);
				const FVector3f T0(B0.X, B0.Y, Z1);
				const FVector3f T1(B1.X, B1.Y, Z1);

				Out.AddQuad(B0, B1, T1, T0);
				Out.AddTri(CenterTop, T0, T1);
				Out.AddTri(CenterBot, B1, B0);
			}
		}

		void BuildSteppedPedestal(FTriBuilder& Out)
		{
			// 3 concentric circular stone tiers (wide base 500cm -> mid 445cm -> top dais 390cm)
			BuildCylinderTier(Out, 510.0f, 0.0f, 26.0f, 72);
			BuildCylinderTier(Out, 450.0f, 26.0f, 52.0f, 72);
			BuildCylinderTier(Out, 392.0f, 52.0f, 78.0f, 72);
		}

		void BuildCanyonTerrain(FTriBuilder& Out)
		{
			// 80x80 procedural volcanic canyon floor opening into a distant bright valley (+X)
			const int32 GridN = 80;
			const float HalfSize = 5500.0f;

			TArray<FVector3f> Grid;
			Grid.SetNumUninitialized((GridN + 1) * (GridN + 1));

			for (int32 iy = 0; iy <= GridN; ++iy)
			{
				const float V = static_cast<float>(iy) / static_cast<float>(GridN);
				const float Y = FMath::Lerp(-HalfSize, HalfSize, V);
				for (int32 ix = 0; ix <= GridN; ++ix)
				{
					const float U = static_cast<float>(ix) / static_cast<float>(GridN);
					const float X = FMath::Lerp(-HalfSize, HalfSize, U);

					const float DistFromCenter = FMath::Sqrt(X * X + Y * Y);
					// Flat sanctuary clearing around the monument dais
					const float ClearingMask = FMath::SmoothStep(560.0f, 1300.0f, DistFromCenter);

					// Canyon corridor: open valley along X axis, towering canyon cliffs on +/-Y flanks
					const float CorridorHalfWidth = 950.0f + FMath::Max(0.0f, X * 0.22f);
					const float WallFactor = FMath::SmoothStep(CorridorHalfWidth, CorridorHalfWidth + 1600.0f, FMath::Abs(Y));

					// Stratified basalt noise
					const float N1 = HashNoise3(X * 0.35f, Y * 0.35f, 0.0f, 7);
					const float N2 = HashNoise3(X * 1.15f, Y * 1.15f, 50.0f, 19);
					float Height = WallFactor * (1350.0f + N1 * 520.0f + N2 * 160.0f);

					// Quantize cliff ledges slightly for volcanic basalt mesa feel
					if (WallFactor > 0.15f)
					{
						const float StepH = 140.0f;
						const float Stepped = FMath::FloorToFloat(Height / StepH) * StepH;
						Height = FMath::Lerp(Height, Stepped + FMath::SmoothStep(0.0f, 1.0f, FMath::Frac(Height / StepH)) * StepH, 0.45f);
					}

					// Gentle rocky undulation on the canyon floor
					Height += (1.0f - WallFactor) * ClearingMask * (48.0f + N1 * 45.0f + N2 * 22.0f);
					// Subtle distant horizon mesa silhouettes far along +X
					if (X > 3200.0f)
					{
						const float FarFade = FMath::SmoothStep(3200.0f, 5200.0f, X);
						Height += FarFade * (FMath::Abs(Y) > 650.0f ? 420.0f : 35.0f);
					}

					Grid[iy * (GridN + 1) + ix] = FVector3f(X, Y, Height * ClearingMask);
				}
			}

			for (int32 iy = 0; iy < GridN; ++iy)
			{
				for (int32 ix = 0; ix < GridN; ++ix)
				{
					const int32 I00 = iy * (GridN + 1) + ix;
					const int32 I10 = I00 + 1;
					const int32 I01 = I00 + (GridN + 1);
					const int32 I11 = I01 + 1;
					Out.AddQuad(Grid[I00], Grid[I01], Grid[I11], Grid[I10]);
				}
			}
		}

		void BuildBasaltCliff(FTriBuilder& Out, int32 Seed)
		{
			// Sculpted jagged volcanic basalt crag (18 angular segments x 12 vertical strata rings)
			const int32 Segs = 18;
			const int32 Rings = 12;
			const float BaseR = 320.0f;
			const float Height = 760.0f;

			TArray<FVector3f> RingVerts;
			RingVerts.SetNumUninitialized((Rings + 1) * Segs);

			for (int32 r = 0; r <= Rings; ++r)
			{
				const float T = static_cast<float>(r) / static_cast<float>(Rings);
				const float Z = T * Height;
				// Taper with rugged basalt ledges
				const float Ledge = 1.0f - 0.62f * FMath::Pow(T, 1.35f) + 0.08f * FMath::Sin(T * PI * 5.0f + Seed);

				for (int32 s = 0; s < Segs; ++s)
				{
					const float Ang = (2.0f * PI * s) / Segs;
					const float DirX = FMath::Cos(Ang);
					const float DirY = FMath::Sin(Ang);
					const float Crag = 0.72f + 0.42f * FMath::Abs(HashNoise3(DirX * 180.0f, DirY * 180.0f, Z * 0.6f, Seed));
					const float Rad = BaseR * Ledge * Crag * (1.0f - 0.25f * FMath::Pow(T, 3.0f));
					RingVerts[r * Segs + s] = FVector3f(DirX * Rad, DirY * Rad, Z);
				}
			}

			for (int32 r = 0; r < Rings; ++r)
			{
				for (int32 s = 0; s < Segs; ++s)
				{
					const int32 SNext = (s + 1) % Segs;
					const FVector3f& V00 = RingVerts[r * Segs + s];
					const FVector3f& V10 = RingVerts[r * Segs + SNext];
					const FVector3f& V01 = RingVerts[(r + 1) * Segs + s];
					const FVector3f& V11 = RingVerts[(r + 1) * Segs + SNext];
					Out.AddQuad(V00, V10, V11, V01);
				}
			}

			// Cap craggy summit
			const FVector3f Peak(
				HashNoise3(10.0f, 20.0f, 30.0f, Seed) * 50.0f,
				HashNoise3(40.0f, 50.0f, 60.0f, Seed) * 50.0f,
				Height + 45.0f);
			for (int32 s = 0; s < Segs; ++s)
			{
				const int32 SNext = (s + 1) % Segs;
				Out.AddTri(Peak, RingVerts[Rings * Segs + s], RingVerts[Rings * Segs + SNext]);
			}
		}

		void BuildBoulder(FTriBuilder& Out, int32 Seed)
		{
			// Faceted volcanic boulder (10x6 displaced sphere)
			const int32 Lon = 10;
			const int32 Lat = 6;
			const float BaseR = 75.0f;

			auto EvalPt = [Seed, BaseR](float Theta, float Phi) -> FVector3f
			{
				const float SinP = FMath::Sin(Phi);
				const float X = SinP * FMath::Cos(Theta);
				const float Y = SinP * FMath::Sin(Theta);
				const float Z = FMath::Cos(Phi) * 0.72f; // slightly flattened boulder
				const float N = 0.76f + 0.36f * FMath::Abs(HashNoise3(X * 220.0f, Y * 220.0f, Z * 220.0f, Seed));
				return FVector3f(X * BaseR * N, Y * BaseR * N, (Z + 0.35f) * BaseR * N);
			};

			for (int32 j = 0; j < Lat; ++j)
			{
				const float P0 = (PI * j) / Lat;
				const float P1 = (PI * (j + 1)) / Lat;
				for (int32 i = 0; i < Lon; ++i)
				{
					const float T0 = (2.0f * PI * i) / Lon;
					const float T1 = (2.0f * PI * (i + 1)) / Lon;
					const FVector3f V00 = EvalPt(T0, P0);
					const FVector3f V10 = EvalPt(T1, P0);
					const FVector3f V01 = EvalPt(T0, P1);
					const FVector3f V11 = EvalPt(T1, P1);
					if (j > 0)       Out.AddTri(V00, V01, V10);
					if (j < Lat - 1) Out.AddTri(V10, V01, V11);
				}
			}
		}
	}

	UMaterial* GetOrCreateHeadlessPBRMaterial()
	{
		const FString PackagePath = TEXT("/Game/Materials/M_HeadlessPBR");
		const FString ObjectPath = TEXT("/Game/Materials/M_HeadlessPBR.M_HeadlessPBR");
		if (UMaterial* Existing = LoadObject<UMaterial>(nullptr, *ObjectPath))
		{
			return Existing;
		}

		UPackage* Package = CreatePackage(*PackagePath);
		Package->FullyLoad();

		UMaterial* Mat = NewObject<UMaterial>(Package, TEXT("M_HeadlessPBR"), RF_Public | RF_Standalone);
		UMaterialEditorOnlyData* EditorData = Mat->GetEditorOnlyData();

		auto* BaseColorParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
		BaseColorParam->ParameterName = TEXT("BaseColor");
		BaseColorParam->DefaultValue = FLinearColor(0.15f, 0.15f, 0.16f, 1.0f);
		EditorData->ExpressionCollection.Expressions.Add(BaseColorParam);
		EditorData->BaseColor.Expression = BaseColorParam;

		auto* EmissiveParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
		EmissiveParam->ParameterName = TEXT("EmissiveColor");
		EmissiveParam->DefaultValue = FLinearColor::Black;
		EditorData->ExpressionCollection.Expressions.Add(EmissiveParam);
		EditorData->EmissiveColor.Expression = EmissiveParam;

		auto* MetallicParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
		MetallicParam->ParameterName = TEXT("Metallic");
		MetallicParam->DefaultValue = 0.0f;
		EditorData->ExpressionCollection.Expressions.Add(MetallicParam);
		EditorData->Metallic.Expression = MetallicParam;

		auto* RoughnessParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
		RoughnessParam->ParameterName = TEXT("Roughness");
		RoughnessParam->DefaultValue = 0.65f;
		EditorData->ExpressionCollection.Expressions.Add(RoughnessParam);
		EditorData->Roughness.Expression = RoughnessParam;

		Mat->PreEditChange(nullptr);
		Mat->PostEditChange();
		SaveAssetPackage(Package, Mat);
		return Mat;
	}

	UStaticMesh* GetOrCreateProceduralMesh(const FString& SpecName)
	{
		FString Kind = SpecName;
		int32 Seed = 1;
		int32 ColonIdx = INDEX_NONE;
		if (SpecName.FindChar(TEXT(':'), ColonIdx))
		{
			Kind = SpecName.Left(ColonIdx);
			Seed = FCString::Atoi(*SpecName.Mid(ColonIdx + 1));
		}

		FString AssetName;
		FTriBuilder Builder;
		bool bSmooth = false;

		if (Kind.Equals(TEXT("Octahedron"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_MonolithOctahedron");
			BuildOctahedron(Builder);
		}
		else if (Kind.Equals(TEXT("PortalRing"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_PortalRing");
			BuildPortalRing(Builder);
		}
		else if (Kind.Equals(TEXT("GlowRing"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_PortalGlowRing");
			BuildGlowRing(Builder);
		}
		else if (Kind.Equals(TEXT("SteppedPedestal"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_SteppedPedestal");
			BuildSteppedPedestal(Builder);
		}
		else if (Kind.Equals(TEXT("CanyonTerrain"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_CanyonTerrain");
			BuildCanyonTerrain(Builder);
			bSmooth = false; // crisp faceted volcanic canyon stone
		}
		else if (Kind.Equals(TEXT("BasaltCliff"), ESearchCase::IgnoreCase))
		{
			AssetName = FString::Printf(TEXT("SM_BasaltCliff_%d"), Seed);
			BuildBasaltCliff(Builder, Seed);
		}
		else if (Kind.Equals(TEXT("Boulder"), ESearchCase::IgnoreCase))
		{
			AssetName = FString::Printf(TEXT("SM_Boulder_%d"), Seed);
			BuildBoulder(Builder, Seed);
		}
		else
		{
			return nullptr;
		}

		const FString PackagePath = FString::Printf(TEXT("/Game/Meshes/%s"), *AssetName);
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackagePath, *AssetName);
		if (UStaticMesh* Existing = LoadObject<UStaticMesh>(nullptr, *ObjectPath))
		{
			return Existing;
		}

		return BuildAndSaveStaticMesh(PackagePath, AssetName, Builder, bSmooth);
	}
}
