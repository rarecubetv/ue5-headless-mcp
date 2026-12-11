#include "HeadlessProceduralBuilder.h"

#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace UE::UnrealHeadlessMCP
{
	namespace
	{
		// In Unreal Engine 5, front-facing triangle (A, B, C) has outward normal:
		//   CrossProduct(C - A, B - A)
		// (see StaticMeshOperations.cpp: CrossProduct(DPosition2, DPosition1))
		struct FTriBuilder
		{
			TArray<FVector3f> Positions;
			TArray<FIntVector> Triangles;

			int32 AddVert(const FVector3f& P)
			{
				return Positions.Add(P);
			}

			void AddTriIdx(int32 I0, int32 I1, int32 I2)
			{
				Triangles.Add(FIntVector(I0, I1, I2));
			}

			void AddQuadIdx(int32 I0, int32 I1, int32 I2, int32 I3)
			{
				AddTriIdx(I0, I1, I2);
				AddTriIdx(I0, I2, I3);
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

			// Helper that automatically flips winding if Cross(C-A, B-A) opposes ExpectedOutward
			void AddQuadOutward(const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, const FVector3f& ExpectedOutward)
			{
				const FVector3f N = FVector3f::CrossProduct(C - A, B - A);
				if (FVector3f::DotProduct(N, ExpectedOutward) >= 0.0f)
				{
					AddQuad(A, B, C, D);
				}
				else
				{
					AddQuad(A, D, C, B);
				}
			}
		};

		float HashNoise3(float X, float Y, float Z, int32 Seed)
		{
			const float S = static_cast<float>(Seed) * 19.19f;
			return FMath::Sin(X * 0.011f + S) * FMath::Cos(Y * 0.013f - S * 0.5f) * 0.50f
				+ FMath::Sin((X * 0.029f + Z * 0.023f) + S * 1.7f) * 0.28f
				+ FMath::Cos((Y * 0.047f - X * 0.037f) + Z * 0.031f) * 0.14f
				+ FMath::Sin(X * 0.091f + Y * 0.083f + Z * 0.071f + S) * 0.08f;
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

		UStaticMesh* BuildAndSaveStaticMesh(
			const FString& PackagePath,
			const FString& AssetName,
			const FTriBuilder& Builder,
			bool bSmoothNormals,
			bool bBuildCollision)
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

			// Area-weighted smooth normals across shared vertices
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
			BuildParams.bBuildSimpleCollision = bBuildCollision;
			BuildParams.bFastBuild = true;
			StaticMesh->BuildFromMeshDescriptions({ &MeshDesc }, BuildParams);

			// Real per-poly collision so FPS players walk cleanly on canyon terrain, stairs, and cliffs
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

			// Distance fields for clean Software Lumen GI & Reflections
			StaticMesh->bGenerateMeshDistanceField = true;
			StaticMesh->PostEditChange();
			SaveAssetPackage(Package, StaticMesh);
			return StaticMesh;
		}

		void BuildOctahedron(FTriBuilder& Out)
		{
			// Sculpted elongated brushed-obsidian crystal spire (height 330cm, width 176cm)
			const float W = 88.0f;
			const float H = 165.0f;
			const FVector3f Top(0.0f, 0.0f, H);
			const FVector3f Bot(0.0f, 0.0f, -H);
			const FVector3f PX(W, 0.0f, 0.0f);
			const FVector3f NX(-W, 0.0f, 0.0f);
			const FVector3f PY(0.0f, W, 0.0f);
			const FVector3f NY(0.0f, -W, 0.0f);

			// Upper 4 faces (outward Cross(C-A, B-A) > 0)
			Out.AddTri(Top, PY, PX);
			Out.AddTri(Top, NX, PY);
			Out.AddTri(Top, NY, NX);
			Out.AddTri(Top, PX, NY);
			// Lower 4 faces (outward)
			Out.AddTri(Bot, PX, PY);
			Out.AddTri(Bot, PY, NX);
			Out.AddTri(Bot, NX, NY);
			Out.AddTri(Bot, NY, PX);
		}

		// Builds a watertight 360-deg ring in the Y-Z plane (normal along X).
		// Each profile strip shares vertices around the circle for silky smooth circumferential
		// shading while keeping sharp bevel creases between adjacent profile faces.
		void BuildClosedRingProfile(FTriBuilder& Out, int32 Segments, const TArray<FVector2f>& Profile, bool bSmoothProfile)
		{
			const int32 PCount = Profile.Num();
			auto EvalRingPt = [](float AngleRad, float Radial, float AxialX) -> FVector3f
			{
				return FVector3f(AxialX, FMath::Cos(AngleRad) * Radial, FMath::Sin(AngleRad) * Radial);
			};

			if (bSmoothProfile)
			{
				TArray<int32> VertGrid;
				VertGrid.SetNumUninitialized(Segments * PCount);
				for (int32 s = 0; s < Segments; ++s)
				{
					const float A = (2.0f * PI * s) / Segments;
					for (int32 p = 0; p < PCount; ++p)
					{
						VertGrid[s * PCount + p] = Out.AddVert(EvalRingPt(A, Profile[p].X, Profile[p].Y));
					}
				}
				for (int32 s = 0; s < Segments; ++s)
				{
					const int32 SNext = (s + 1) % Segments;
					for (int32 p = 0; p < PCount; ++p)
					{
						const int32 PNext = (p + 1) % PCount;
						const int32 I00 = VertGrid[s * PCount + p];
						const int32 I01 = VertGrid[s * PCount + PNext];
						const int32 I11 = VertGrid[SNext * PCount + PNext];
						const int32 I10 = VertGrid[SNext * PCount + p];
						// Outward winding verified: Cross(I11-I00, I01-I00) points outward!
						Out.AddQuadIdx(I00, I01, I11, I10);
					}
				}
			}
			else
			{
				// Separate vertex ring per profile face -> smooth circle, razor-sharp bevel edges!
				for (int32 p = 0; p < PCount; ++p)
				{
					const FVector2f& Pr0 = Profile[p];
					const FVector2f& Pr1 = Profile[(p + 1) % PCount];

					TArray<int32> StripA;
					TArray<int32> StripB;
					StripA.SetNumUninitialized(Segments);
					StripB.SetNumUninitialized(Segments);
					for (int32 s = 0; s < Segments; ++s)
					{
						const float A = (2.0f * PI * s) / Segments;
						StripA[s] = Out.AddVert(EvalRingPt(A, Pr0.X, Pr0.Y));
						StripB[s] = Out.AddVert(EvalRingPt(A, Pr1.X, Pr1.Y));
					}
					for (int32 s = 0; s < Segments; ++s)
					{
						const int32 SNext = (s + 1) % Segments;
						Out.AddQuadIdx(StripA[s], StripB[s], StripB[SNext], StripA[SNext]);
					}
				}
			}
		}

		void BuildPortalRing(FTriBuilder& Out)
		{
			// Monumental dark gunmetal chamfered ring (Outer R=344cm, Inner R=264cm, Depth=112cm)
			// Watertight 360-degree closed ring whose lower arc embeds cleanly into the pedestal cradle
			const float RIn = 264.0f;
			const float ROut = 344.0f;
			const float D = 56.0f;
			const float Ch = 12.0f;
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
			BuildClosedRingProfile(Out, 96, Profile, /*bSmoothProfile=*/false);
		}

		void BuildGlowRing(FTriBuilder& Out)
		{
			// Sleek 360-deg luminous electric cyan-blue outer halo tube hugging the portal rim
			const float CenterR = 358.0f;
			const float TubeR = 11.5f;
			const int32 TubeSegs = 12;
			TArray<FVector2f> CircleProfile;
			CircleProfile.Reserve(TubeSegs);
			// CCW in (R, X) plane for outward winding
			for (int32 i = 0; i < TubeSegs; ++i)
			{
				const float Ang = (2.0f * PI * i) / TubeSegs;
				CircleProfile.Add(FVector2f(CenterR + FMath::Cos(Ang) * TubeR, FMath::Sin(Ang) * TubeR));
			}
			BuildClosedRingProfile(Out, 96, CircleProfile, /*bSmoothProfile=*/true);
		}

		void BuildPedestalGlowRing(FTriBuilder& Out)
		{
			// Thin horizontal glowing cyan accent ring inlaid around the top dais perimeter (XY plane)
			const float RingR = 390.0f;
			const float TubeR = 4.2f;
			const int32 Segs = 96;
			const int32 TubeSegs = 10;

			TArray<int32> VertGrid;
			VertGrid.SetNumUninitialized(Segs * TubeSegs);
			for (int32 s = 0; s < Segs; ++s)
			{
				const float A = (2.0f * PI * s) / Segs;
				const float CosA = FMath::Cos(A);
				const float SinA = FMath::Sin(A);
				for (int32 t = 0; t < TubeSegs; ++t)
				{
					const float B = (2.0f * PI * t) / TubeSegs;
					const float Rad = RingR + FMath::Cos(B) * TubeR;
					const float Z = FMath::Sin(B) * TubeR;
					VertGrid[s * TubeSegs + t] = Out.AddVert(FVector3f(CosA * Rad, SinA * Rad, Z));
				}
			}

			for (int32 s = 0; s < Segs; ++s)
			{
				const int32 SNext = (s + 1) % Segs;
				for (int32 t = 0; t < TubeSegs; ++t)
				{
					const int32 TNext = (t + 1) % TubeSegs;
					const int32 I00 = VertGrid[s * TubeSegs + t];
					const int32 I01 = VertGrid[s * TubeSegs + TNext];
					const int32 I11 = VertGrid[SNext * TubeSegs + TNext];
					const int32 I10 = VertGrid[SNext * TubeSegs + t];
					// Outward normal check at s=0, t=0: (I00, I01, I11, I10) -> Cross((0,+dY,+dZ),(0,0,+dZ)) = (+X) OUTWARD!
					Out.AddQuadIdx(I00, I01, I11, I10);
				}
			}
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

				// Outward side wall: Cross(T1-B0, T0-B0) points radially outward
				Out.AddQuad(B0, T0, T1, B1);
				// Upward top cap (+Z): Cross(T0-CenterTop, T1-CenterTop) points +Z
				Out.AddTri(CenterTop, T1, T0);
				// Downward bottom cap (-Z)
				Out.AddTri(CenterBot, B0, B1);
			}
		}

		// Adds an architectural cradle buttress block (used on left & right base of the portal ring)
		void BuildCradleWing(FTriBuilder& Out, float SignY)
		{
			const float XMin = -84.0f;
			const float XMax = 84.0f;
			const float ZBot = 68.0f;
			const float ZTopOuter = 198.0f;
			const float ZTopInner = 112.0f;
			const float YInner = SignY * 185.0f;
			const float YOuter = SignY * 375.0f;
			const float YMin = FMath::Min(YInner, YOuter);
			const float YMax = FMath::Max(YInner, YOuter);
			const float ZTopMinY = (SignY > 0.0f) ? ZTopInner : ZTopOuter;
			const float ZTopMaxY = (SignY > 0.0f) ? ZTopOuter : ZTopInner;

			const FVector3f B00(XMin, YMin, ZBot);
			const FVector3f B10(XMax, YMin, ZBot);
			const FVector3f B01(XMin, YMax, ZBot);
			const FVector3f B11(XMax, YMax, ZBot);

			const FVector3f T00(XMin, YMin, ZTopMinY);
			const FVector3f T10(XMax, YMin, ZTopMinY);
			const FVector3f T01(XMin, YMax, ZTopMaxY);
			const FVector3f T11(XMax, YMax, ZTopMaxY);

			Out.AddQuadOutward(B00, B01, T01, T00, FVector3f(-1, 0, 0)); // -X front
			Out.AddQuadOutward(B10, B11, T11, T10, FVector3f(1, 0, 0));  // +X back
			Out.AddQuadOutward(B00, B10, T10, T00, FVector3f(0, -1, 0)); // -Y side
			Out.AddQuadOutward(B01, B11, T11, T01, FVector3f(0, 1, 0));  // +Y side
			Out.AddQuadOutward(T00, T01, T11, T10, FVector3f(0, 0, 1));  // +Z sloped top
			Out.AddQuadOutward(B00, B10, B11, B01, FVector3f(0, 0, -1)); // -Z bottom
		}

		void BuildSteppedPedestal(FTriBuilder& Out)
		{
			// 3 concentric circular stone tiers (base sunken to Z=-14 so zero z-fighting with terrain at Z=-4)
			BuildCylinderTier(Out, 520.0f, -14.0f, 24.0f, 96);
			BuildCylinderTier(Out, 456.0f, 24.0f, 50.0f, 96);
			BuildCylinderTier(Out, 396.0f, 50.0f, 76.0f, 96);

			// Twin sculpted cradle wings anchoring the portal ring into the dais (matches reference silhouette)
			BuildCradleWing(Out, -1.0f);
			BuildCradleWing(Out, 1.0f);
		}

		void BuildCanyonTerrain(FTriBuilder& Out)
		{
			// 112x112 indexed smooth procedural volcanic canyon basin opening to a glowing twilight horizon (+X)
			const int32 GridN = 112;
			const float HalfSize = 5800.0f;

			TArray<int32> GridIdx;
			GridIdx.SetNumUninitialized((GridN + 1) * (GridN + 1));

			for (int32 iy = 0; iy <= GridN; ++iy)
			{
				const float V = static_cast<float>(iy) / static_cast<float>(GridN);
				const float Y = FMath::Lerp(-HalfSize, HalfSize, V);
				for (int32 ix = 0; ix <= GridN; ++ix)
				{
					const float U = static_cast<float>(ix) / static_cast<float>(GridN);
					const float X = FMath::Lerp(-HalfSize, HalfSize, U);

					const float DistFromCenter = FMath::Sqrt(X * X + Y * Y);
					// Flat sanctuary clearing around the monument dais (Z = -4cm, zero z-fighting)
					const float ClearingMask = FMath::SmoothStep(560.0f, 1320.0f, DistFromCenter);

					// Open vista corridor along X axis, dramatic sculpted basalt walls on +/-Y flanks
					const float CorridorHalfWidth = 960.0f + FMath::Max(0.0f, X * 0.24f);
					const float WallFactor = FMath::SmoothStep(CorridorHalfWidth, CorridorHalfWidth + 1650.0f, FMath::Abs(Y));

					const float N1 = HashNoise3(X * 0.32f, Y * 0.32f, 0.0f, 7);
					const float N2 = HashNoise3(X * 1.05f, Y * 1.05f, 50.0f, 19);
					float Height = WallFactor * (1380.0f + N1 * 540.0f + N2 * 170.0f);

					if (WallFactor > 0.15f)
					{
						const float StepH = 145.0f;
						const float Stepped = FMath::FloorToFloat(Height / StepH) * StepH;
						Height = FMath::Lerp(Height, Stepped + FMath::SmoothStep(0.0f, 1.0f, FMath::Frac(Height / StepH)) * StepH, 0.42f);
					}

					// Gentle rocky undulation on the walkable canyon floor
					Height += (1.0f - WallFactor) * ClearingMask * (36.0f + N1 * 38.0f + N2 * 16.0f);

					// Distant horizon ridge framing the sunset vista
					if (X > 3400.0f)
					{
						const float FarFade = FMath::SmoothStep(3400.0f, 5500.0f, X);
						Height += FarFade * (FMath::Abs(Y) > 720.0f ? 460.0f : 28.0f);
					}

					const float FinalZ = -4.0f + Height * ClearingMask;
					GridIdx[iy * (GridN + 1) + ix] = Out.AddVert(FVector3f(X, Y, FinalZ));
				}
			}

			for (int32 iy = 0; iy < GridN; ++iy)
			{
				for (int32 ix = 0; ix < GridN; ++ix)
				{
					const int32 I00 = GridIdx[iy * (GridN + 1) + ix];
					const int32 I10 = GridIdx[iy * (GridN + 1) + (ix + 1)];
					const int32 I01 = GridIdx[(iy + 1) * (GridN + 1) + ix];
					const int32 I11 = GridIdx[(iy + 1) * (GridN + 1) + (ix + 1)];
					// Outward +Z upward winding verified
					Out.AddQuadIdx(I00, I01, I11, I10);
				}
			}
		}

		void BuildBasaltCliff(FTriBuilder& Out, int32 Seed)
		{
			// High-resolution indexed watertight volcanic basalt crag (28 segs x 18 strata rings)
			const int32 Segs = 28;
			const int32 Rings = 18;
			const float BaseR = 325.0f;
			const float Height = 780.0f;

			TArray<int32> RingIdx;
			RingIdx.SetNumUninitialized((Rings + 1) * Segs);

			for (int32 r = 0; r <= Rings; ++r)
			{
				const float T = static_cast<float>(r) / static_cast<float>(Rings);
				const float Z = T * Height;
				const float Ledge = 1.0f - 0.64f * FMath::Pow(T, 1.32f) + 0.08f * FMath::Sin(T * PI * 5.0f + Seed);

				for (int32 s = 0; s < Segs; ++s)
				{
					const float Ang = (2.0f * PI * s) / Segs;
					const float DirX = FMath::Cos(Ang);
					const float DirY = FMath::Sin(Ang);
					const float Crag = 0.72f + 0.42f * FMath::Abs(HashNoise3(DirX * 180.0f, DirY * 180.0f, Z * 0.6f, Seed));
					const float Rad = BaseR * Ledge * Crag * (1.0f - 0.25f * FMath::Pow(T, 3.0f));
					RingIdx[r * Segs + s] = Out.AddVert(FVector3f(DirX * Rad, DirY * Rad, Z));
				}
			}

			for (int32 r = 0; r < Rings; ++r)
			{
				for (int32 s = 0; s < Segs; ++s)
				{
					const int32 SNext = (s + 1) % Segs;
					const int32 I00 = RingIdx[r * Segs + s];
					const int32 I10 = RingIdx[r * Segs + SNext];
					const int32 I01 = RingIdx[(r + 1) * Segs + s];
					const int32 I11 = RingIdx[(r + 1) * Segs + SNext];
					// Outward winding verified: Cross(I11-I00, I01-I00) points radially outward!
					Out.AddQuadIdx(I00, I01, I11, I10);
				}
			}

			// Watertight craggy summit cap (+Z outward)
			const int32 PeakIdx = Out.AddVert(FVector3f(
				HashNoise3(10.0f, 20.0f, 30.0f, Seed) * 45.0f,
				HashNoise3(40.0f, 50.0f, 60.0f, Seed) * 45.0f,
				Height + 45.0f));
			for (int32 s = 0; s < Segs; ++s)
			{
				const int32 SNext = (s + 1) % Segs;
				Out.AddTriIdx(PeakIdx, RingIdx[Rings * Segs + SNext], RingIdx[Rings * Segs + s]);
			}

			// Watertight base cap (-Z downward) for clean Mesh Distance Fields
			const int32 BaseCenterIdx = Out.AddVert(FVector3f(0.0f, 0.0f, 0.0f));
			for (int32 s = 0; s < Segs; ++s)
			{
				const int32 SNext = (s + 1) % Segs;
				Out.AddTriIdx(BaseCenterIdx, RingIdx[s], RingIdx[SNext]);
			}
		}

		void BuildBoulder(FTriBuilder& Out, int32 Seed)
		{
			// Indexed smooth watertight volcanic boulder (16x10 displaced sphere)
			const int32 Lon = 16;
			const int32 Lat = 10;
			const float BaseR = 76.0f;

			auto EvalPt = [Seed, BaseR](float Theta, float Phi) -> FVector3f
			{
				const float SinP = FMath::Sin(Phi);
				const float X = SinP * FMath::Cos(Theta);
				const float Y = SinP * FMath::Sin(Theta);
				const float Z = FMath::Cos(Phi) * 0.72f;
				const float N = 0.76f + 0.34f * FMath::Abs(HashNoise3(X * 220.0f, Y * 220.0f, Z * 220.0f, Seed));
				return FVector3f(X * BaseR * N, Y * BaseR * N, (Z + 0.35f) * BaseR * N);
			};

			const int32 NorthIdx = Out.AddVert(EvalPt(0.0f, 0.0f));
			const int32 SouthIdx = Out.AddVert(EvalPt(0.0f, PI));

			TArray<int32> MidIdx;
			MidIdx.SetNumUninitialized((Lat - 1) * Lon);
			for (int32 j = 1; j < Lat; ++j)
			{
				const float Phi = (PI * j) / Lat;
				for (int32 i = 0; i < Lon; ++i)
				{
					const float Theta = (2.0f * PI * i) / Lon;
					MidIdx[(j - 1) * Lon + i] = Out.AddVert(EvalPt(Theta, Phi));
				}
			}

			// North cap (outward)
			for (int32 i = 0; i < Lon; ++i)
			{
				const int32 INext = (i + 1) % Lon;
				Out.AddTriIdx(NorthIdx, MidIdx[INext], MidIdx[i]);
			}

			// Mid bands (outward winding verified: Cross(I01-I00, I10-I00) points outward!)
			for (int32 j = 0; j < Lat - 2; ++j)
			{
				for (int32 i = 0; i < Lon; ++i)
				{
					const int32 INext = (i + 1) % Lon;
					const int32 I00 = MidIdx[j * Lon + i];
					const int32 I10 = MidIdx[j * Lon + INext];
					const int32 I01 = MidIdx[(j + 1) * Lon + i];
					const int32 I11 = MidIdx[(j + 1) * Lon + INext];
					Out.AddTriIdx(I00, I10, I01);
					Out.AddTriIdx(I10, I11, I01);
				}
			}

			// South cap (outward)
			const int32 LastRow = (Lat - 2) * Lon;
			for (int32 i = 0; i < Lon; ++i)
			{
				const int32 INext = (i + 1) % Lon;
				Out.AddTriIdx(SouthIdx, MidIdx[LastRow + i], MidIdx[LastRow + INext]);
			}
		}
	}

	UMaterial* GetOrCreateHeadlessPBRMaterial(bool bForceRebuild)
	{
		const FString PackagePath = TEXT("/Game/Materials/M_HeadlessPBR");
		const FString ObjectPath = TEXT("/Game/Materials/M_HeadlessPBR.M_HeadlessPBR");
		if (!bForceRebuild)
		{
			if (UMaterial* Existing = LoadObject<UMaterial>(nullptr, *ObjectPath))
			{
				return Existing;
			}
		}

		UPackage* Package = CreatePackage(*PackagePath);
		Package->FullyLoad();

		UMaterial* Mat = NewObject<UMaterial>(Package, TEXT("M_HeadlessPBR"), RF_Public | RF_Standalone);
		UMaterialEditorOnlyData* EditorData = Mat->GetEditorOnlyData();

		auto* BaseColorParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
		BaseColorParam->ParameterName = TEXT("BaseColor");
		BaseColorParam->DefaultValue = FLinearColor(0.15f, 0.15f, 0.16f, 1.0f);
		EditorData->ExpressionCollection.Expressions.Add(BaseColorParam);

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

		auto* NoiseStrengthParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
		NoiseStrengthParam->ParameterName = TEXT("NoiseStrength");
		NoiseStrengthParam->DefaultValue = 0.35f;
		EditorData->ExpressionCollection.Expressions.Add(NoiseStrengthParam);

		// Fast pure-ALU world-space 3D procedural noise for natural rock/metal surface breakup
		auto* WorldNoise = NewObject<UMaterialExpressionNoise>(Mat);
		WorldNoise->NoiseFunction = NOISEFUNCTION_ValueALU;
		WorldNoise->Quality = 1;
		WorldNoise->Levels = 3;
		WorldNoise->LevelScale = 2.3f;
		WorldNoise->Scale = 0.008f;
		WorldNoise->bTurbulence = false;
		WorldNoise->OutputMin = 0.0f;
		WorldNoise->OutputMax = 1.0f;
		EditorData->ExpressionCollection.Expressions.Add(WorldNoise);

		// BaseColor tonal breakup: BaseColor * Lerp(1.0, Lerp(0.62, 1.38, Noise), NoiseStrength)
		auto* ToneRange = NewObject<UMaterialExpressionLinearInterpolate>(Mat);
		ToneRange->ConstA = 0.62f;
		ToneRange->ConstB = 1.38f;
		ToneRange->Alpha.Expression = WorldNoise;
		EditorData->ExpressionCollection.Expressions.Add(ToneRange);

		auto* ToneBlend = NewObject<UMaterialExpressionLinearInterpolate>(Mat);
		ToneBlend->ConstA = 1.0f;
		ToneBlend->B.Expression = ToneRange;
		ToneBlend->Alpha.Expression = NoiseStrengthParam;
		EditorData->ExpressionCollection.Expressions.Add(ToneBlend);

		auto* FinalBaseColor = NewObject<UMaterialExpressionMultiply>(Mat);
		FinalBaseColor->A.Expression = BaseColorParam;
		FinalBaseColor->B.Expression = ToneBlend;
		EditorData->ExpressionCollection.Expressions.Add(FinalBaseColor);
		EditorData->BaseColor.Expression = FinalBaseColor;

		// Roughness micro-variation: Clamp(Roughness * Lerp(1.0, Lerp(0.72, 1.28, Noise), NoiseStrength), 0.04, 0.98)
		auto* RoughRange = NewObject<UMaterialExpressionLinearInterpolate>(Mat);
		RoughRange->ConstA = 0.72f;
		RoughRange->ConstB = 1.28f;
		RoughRange->Alpha.Expression = WorldNoise;
		EditorData->ExpressionCollection.Expressions.Add(RoughRange);

		auto* RoughBlend = NewObject<UMaterialExpressionLinearInterpolate>(Mat);
		RoughBlend->ConstA = 1.0f;
		RoughBlend->B.Expression = RoughRange;
		RoughBlend->Alpha.Expression = NoiseStrengthParam;
		EditorData->ExpressionCollection.Expressions.Add(RoughBlend);

		auto* ModRoughness = NewObject<UMaterialExpressionMultiply>(Mat);
		ModRoughness->A.Expression = RoughnessParam;
		ModRoughness->B.Expression = RoughBlend;
		EditorData->ExpressionCollection.Expressions.Add(ModRoughness);

		auto* ClampedRoughness = NewObject<UMaterialExpressionClamp>(Mat);
		ClampedRoughness->Input.Expression = ModRoughness;
		ClampedRoughness->MinDefault = 0.04f;
		ClampedRoughness->MaxDefault = 0.98f;
		EditorData->ExpressionCollection.Expressions.Add(ClampedRoughness);
		EditorData->Roughness.Expression = ClampedRoughness;

		Mat->PreEditChange(nullptr);
		Mat->PostEditChange();
		SaveAssetPackage(Package, Mat);
		return Mat;
	}

	UStaticMesh* GetOrCreateProceduralMesh(const FString& SpecName, bool bForceRebuild)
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
		bool bSmooth = true;
		bool bCollision = true;

		if (Kind.Equals(TEXT("Octahedron"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_MonolithOctahedron");
			BuildOctahedron(Builder);
			bSmooth = false;
			bCollision = true;
		}
		else if (Kind.Equals(TEXT("PortalRing"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_PortalRing");
			BuildPortalRing(Builder);
			bSmooth = true; // smooth around circle, crisp bevel edges via split profile strips
			bCollision = true;
		}
		else if (Kind.Equals(TEXT("GlowRing"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_PortalGlowRing");
			BuildGlowRing(Builder);
			bSmooth = true;
			bCollision = false;
		}
		else if (Kind.Equals(TEXT("PedestalGlowRing"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_PedestalGlowRing");
			BuildPedestalGlowRing(Builder);
			bSmooth = true;
			bCollision = false;
		}
		else if (Kind.Equals(TEXT("SteppedPedestal"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_SteppedPedestal");
			BuildSteppedPedestal(Builder);
			bSmooth = false;
			bCollision = true;
		}
		else if (Kind.Equals(TEXT("CanyonTerrain"), ESearchCase::IgnoreCase))
		{
			AssetName = TEXT("SM_CanyonTerrain");
			BuildCanyonTerrain(Builder);
			bSmooth = true;
			bCollision = true;
		}
		else if (Kind.Equals(TEXT("BasaltCliff"), ESearchCase::IgnoreCase))
		{
			AssetName = FString::Printf(TEXT("SM_BasaltCliff_%d"), Seed);
			BuildBasaltCliff(Builder, Seed);
			bSmooth = true;
			bCollision = true;
		}
		else if (Kind.Equals(TEXT("Boulder"), ESearchCase::IgnoreCase))
		{
			AssetName = FString::Printf(TEXT("SM_Boulder_%d"), Seed);
			BuildBoulder(Builder, Seed);
			bSmooth = true;
			bCollision = true;
		}
		else
		{
			return nullptr;
		}

		const FString PackagePath = FString::Printf(TEXT("/Game/Meshes/%s"), *AssetName);
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackagePath, *AssetName);
		if (!bForceRebuild)
		{
			if (UStaticMesh* Existing = LoadObject<UStaticMesh>(nullptr, *ObjectPath))
			{
				return Existing;
			}
		}

		return BuildAndSaveStaticMesh(PackagePath, AssetName, Builder, bSmooth, bCollision);
	}
}
