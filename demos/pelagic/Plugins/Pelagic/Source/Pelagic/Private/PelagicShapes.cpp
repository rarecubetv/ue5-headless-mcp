#include "PelagicShapes.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace Pelagic
{
	void FShape::Sheet(int32 Across, int32 Along, bool bWrap, TFunctionRef<void(int32, int32, FVector3f&, FVector2f&)> At)
	{
		const int32 First = Points.Num(), Start = Faces.Num();
		for (int32 L = 0; L < Along; L++)
		{
			for (int32 C = 0; C < Across; C++)
			{
				FVector3f P;
				FVector2f UV;
				At(C, L, P, UV);
				Points.Add(P);
				UVs.Add(UV);
			}
		}
		const int32 Cells = bWrap ? Across : Across - 1;
		for (int32 L = 0; L + 1 < Along; L++)
		{
			for (int32 C = 0; C < Cells; C++)
			{
				const int32 A = First + L * Across + C, B = First + L * Across + (C + 1) % Across;
				Faces.Add(FIntVector(A, B, A + Across));
				Faces.Add(FIntVector(B, B + Across, A + Across));
			}
		}
		if (!bWrap) return;
		// A tube can be walked either way round, and half of all fins are the mirror of the other half.
		// Whichever way it was, its faces look out: what it holds has to come to more than nothing.
		FVector3f Mid = FVector3f::ZeroVector;
		for (int32 I = First; I < Points.Num(); I++) Mid += Points[I] / float(Points.Num() - First);
		float Holds = 0;
		for (int32 I = Start; I < Faces.Num(); I++)
		{
			const FVector3f A = Points[Faces[I].X] - Mid, B = Points[Faces[I].Y] - Mid, C = Points[Faces[I].Z] - Mid;
			Holds += ((C - A) ^ (B - A)) | A;
		}
		if (Holds < 0) for (int32 I = Start; I < Faces.Num(); I++) Swap(Faces[I].Y, Faces[I].Z);
	}

	void FShape::Finish(bool bInsideOut)
	{
		if (Normals.Num() != Points.Num())
		{
			Normals.Init(FVector3f::ZeroVector, Points.Num());
			for (const FIntVector& F : Faces)
			{
				const FVector3f N = (Points[F.Z] - Points[F.X]) ^ (Points[F.Y] - Points[F.X]);
				Normals[F.X] += N;
				Normals[F.Y] += N;
				Normals[F.Z] += N;
			}
			for (FVector3f& N : Normals) N = N.GetSafeNormal(1e-12f, FVector3f::UpVector);
		}
		if (bInsideOut) for (FIntVector& F : Faces) Swap(F.Y, F.Z);
	}

	UStaticMesh* FShape::Make(UObject* Outer, UMaterialInterface* Material, float Reach) const
	{
		FMeshDescription Mesh;
		FStaticMeshAttributes Attributes(Mesh);
		Attributes.Register();
		Mesh.ReserveNewVertices(Points.Num());
		Mesh.ReserveNewVertexInstances(Points.Num());
		Mesh.ReserveNewTriangles(Faces.Num());
		TVertexAttributesRef<FVector3f> Position = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normal = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UV = Attributes.GetVertexInstanceUVs();
		UV.SetNumChannels(3);
		const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Skin");
		TArray<FVertexInstanceID> Corner;
		Corner.Reserve(Points.Num());
		for (int32 I = 0; I < Points.Num(); I++)
		{
			const FVertexID V = Mesh.CreateVertex();
			Position[V] = Points[I] * 100.f;
			const FVertexInstanceID C = Mesh.CreateVertexInstance(V);
			Normal[C] = Normals[I];
			UV.Set(C, 0, UVs[I]);
			UV.Set(C, 1, FVector2f(Points[I].X, Points[I].Y));
			UV.Set(C, 2, FVector2f(Points[I].Z, 0));
			Corner.Add(C);
		}
		for (const FIntVector& F : Faces)
		{
			// A fin's tip closes to a point; the empty triangles there are left out
			if (((Points[F.Y] - Points[F.X]) ^ (Points[F.Z] - Points[F.X])).SizeSquared() < 1e-16f) continue;
			Mesh.CreateTriangle(Group, { Corner[F.X], Corner[F.Y], Corner[F.Z] });
		}
		UStaticMesh* Static = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient);
		Static->GetStaticMaterials().Add(FStaticMaterial(Material, TEXT("Skin")));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true;
		Params.bBuildSimpleCollision = false;
		Params.bMarkPackageDirty = false;
		Params.bCommitMeshDescription = false;
		Static->BuildFromMeshDescriptions({ &Mesh }, Params);
		if (Reach > 0) Static->SetExtendedBounds(FBoxSphereBounds(FVector::ZeroVector, FVector(Reach * 100.f), Reach * 173.f));
		return Static;
	}

	/** Along the body from the nose: where, how wide, the back and the belly */
	struct FStation { float X, Wide, Top, Bottom; };
	static const FStation DolphinBody[] = {
		{ 1.350f, 0.004f, -0.078f, -0.092f }, { 1.335f, 0.022f, -0.060f, -0.108f }, { 1.29f, 0.036f, -0.052f, -0.120f }, { 1.20f, 0.045f, -0.045f, -0.132f },
		{ 1.115f, 0.060f, -0.026f, -0.145f }, { 1.060f, 0.090f, 0.018f, -0.156f }, { 0.985f, 0.128f, 0.082f, -0.170f }, { 0.880f, 0.165f, 0.132f, -0.188f },
		{ 0.700f, 0.204f, 0.176f, -0.218f }, { 0.450f, 0.240f, 0.218f, -0.250f }, { 0.150f, 0.256f, 0.243f, -0.266f }, { -0.150f, 0.244f, 0.238f, -0.252f },
		{ -0.450f, 0.200f, 0.202f, -0.210f }, { -0.750f, 0.138f, 0.152f, -0.152f }, { -1.000f, 0.082f, 0.106f, -0.100f }, { -1.200f, 0.045f, 0.066f, -0.058f },
		{ -1.340f, 0.034f, 0.034f, -0.030f }, { -1.420f, 0.020f, 0.014f, -0.013f }, { -1.445f, 0.002f, 0.001f, -0.001f }
	};
	static const FStation OrcaBody[] = {
		{ 1.350f, 0.010f, -0.050f, -0.080f }, { 1.335f, 0.056f, -0.006f, -0.122f }, { 1.29f, 0.104f, 0.044f, -0.160f }, { 1.20f, 0.160f, 0.106f, -0.202f },
		{ 1.060f, 0.214f, 0.168f, -0.240f }, { 0.880f, 0.258f, 0.220f, -0.270f }, { 0.700f, 0.288f, 0.254f, -0.294f }, { 0.450f, 0.312f, 0.284f, -0.318f },
		{ 0.150f, 0.318f, 0.296f, -0.324f }, { -0.150f, 0.294f, 0.282f, -0.302f }, { -0.450f, 0.238f, 0.238f, -0.248f }, { -0.750f, 0.166f, 0.180f, -0.180f },
		{ -1.000f, 0.102f, 0.126f, -0.120f }, { -1.200f, 0.056f, 0.080f, -0.072f }, { -1.340f, 0.040f, 0.040f, -0.036f }, { -1.420f, 0.022f, 0.016f, -0.015f }, { -1.445f, 0.002f, 0.001f, -0.001f }
	};
	static float Smooth(float A, float B, float C, float D, float T)
	{
		return 0.5f * (2 * B + (C - A) * T + (2 * A - 5 * B + 4 * C - D) * T * T + (3 * B - A - 3 * C + D) * T * T * T);
	}
	static FStation BodyAt(TConstArrayView<FStation> Body, float At)
	{
		const int32 N = Body.Num(), I = FMath::Clamp(FMath::FloorToInt32(At), 0, N - 2);
		const FStation &A = Body[FMath::Max(I - 1, 0)], &B = Body[I], &C = Body[I + 1], &D = Body[FMath::Min(I + 2, N - 1)];
		const float T = At - I;
		return { Smooth(A.X, B.X, C.X, D.X, T), FMath::Max(Smooth(A.Wide, B.Wide, C.Wide, D.Wide, T), 0.001f), Smooth(A.Top, B.Top, C.Top, D.Top, T), Smooth(A.Bottom, B.Bottom, C.Bottom, D.Bottom, T) };
	}
	static float TailOf(float X) { return (1.35f - X) / 2.95f; }

	/** One fin: from root to tip, a front edge, a back edge and a thickness. Thin is which way it is flat. */
	static void Fin(FShape& S, int32 Loop, int32 Steps, FVector3f Thin, float Shade, TFunctionRef<void(float, FVector3f&, FVector3f&, float&)> At)
	{
		S.Sheet(Loop, Steps + 1, true, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			FVector3f Front, Behind;
			float Thick;
			At(float(L) / Steps, Front, Behind, Thick);
			const float A = UE_TWO_PI * C / Loop, Along = 0.5f - 0.5f * FMath::Cos(A);
			// Round at the front, sharp behind, like a wing
			const float T = FMath::Sin(A) * Thick * FMath::Sqrt(FMath::Max(1.f - Along, 0.f)) * 1.25f;
			P = FMath::Lerp(Front, Behind, Along) + Thin * T;
			UV = FVector2f(TailOf(P.X), Shade);
		});
	}

	static void Trunk(FShape& S, TConstArrayView<FStation> Body, int32 Around, int32 Along)
	{
		S.Sheet(Around, Along, true, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const FStation B = BodyAt(Body, float(L) / (Along - 1) * (Body.Num() - 1));
			const float A = UE_TWO_PI * C / Around;
			P = FVector3f(B.X, FMath::Cos(A) * B.Wide, (B.Top + B.Bottom) * 0.5f + FMath::Sin(A) * (B.Top - B.Bottom) * 0.5f);
			UV = FVector2f(TailOf(B.X), 0.5f + 0.5f * FMath::Sin(A));
		});
	}

	FShape Dolphin(int32 Detail)
	{
		FShape S;
		const int32 Loop = Detail ? 12 : 6, Steps = Detail ? 9 : 4;
		Trunk(S, DolphinBody, Detail ? 28 : 12, Detail ? 55 : 19);
		// The back fin, swept and hooked
		Fin(S, Loop, Steps, FVector3f::RightVector, 0.92f, [](float T, FVector3f& Front, FVector3f& Behind, float& Thick)
		{
			const float Z = 0.20f + T * 0.30f, Sweep = FMath::Pow(T, 1.35f);
			Front = FVector3f(0.10f - Sweep * 0.50f, 0, Z);
			Behind = FVector3f(-0.36f - FMath::Pow(T, 2.6f) * 0.095f + FMath::Sin(T * UE_PI) * 0.062f, 0, Z - 0.012f * (1 - T));
			Thick = 0.026f * (1.02f - T);
		});
		for (const float Side : { -1.f, 1.f })
		{
			// Flippers
			Fin(S, Loop, Steps, FVector3f(0.05f, Side * 0.45f, 0.89f), 0.80f, [Side](float T, FVector3f& Front, FVector3f& Behind, float& Thick)
			{
				const float Y = 0.155f + T * 0.36f, Z = -0.140f - T * 0.185f, Sweep = T * T;
				Front = FVector3f(0.66f - T * 0.10f - Sweep * 0.30f, Side * Y, Z);
				Behind = FVector3f(0.43f - T * 0.10f - Sweep * 0.075f - FMath::Sin(T * UE_PI) * 0.018f, Side * Y, Z);
				Thick = 0.026f * (1.03f - T);
			});
			// Flukes, with the notch between them
			Fin(S, Loop, Steps, FVector3f::UpVector, 0.86f, [Side](float T, FVector3f& Front, FVector3f& Behind, float& Thick)
			{
				const float Y = T * 0.40f;
				Front = FVector3f(-1.255f - FMath::Pow(T, 1.35f) * 0.335f, Side * Y, 0.004f);
				Behind = FVector3f(-1.470f - FMath::Sin(FMath::Min(T * 1.25f, 1.f) * UE_HALF_PI) * 0.085f - T * T * 0.045f, Side * Y, 0.004f);
				Thick = 0.024f * (1.03f - T);
			});
		}
		S.Finish();
		return S;
	}

	FShape Orca()
	{
		FShape S;
		constexpr int32 Loop = 12, Steps = 9;
		Trunk(S, OrcaBody, 30, 52);
		// The fin that gives it away
		Fin(S, Loop, Steps, FVector3f::RightVector, 0.92f, [](float T, FVector3f& Front, FVector3f& Behind, float& Thick)
		{
			const float Z = 0.25f + T * 0.60f;
			Front = FVector3f(0.16f - FMath::Pow(T, 1.2f) * 0.40f, 0, Z);
			Behind = FVector3f(-0.30f - T * 0.02f + FMath::Sin(T * UE_PI) * 0.05f, 0, Z - 0.02f * (1 - T));
			Thick = 0.034f * (1.02f - T);
		});
		for (const float Side : { -1.f, 1.f })
		{
			// Paddles, broad and round
			Fin(S, Loop, Steps, FVector3f(0.05f, Side * 0.45f, 0.89f), 0.80f, [Side](float T, FVector3f& Front, FVector3f& Behind, float& Thick)
			{
				const float Y = 0.20f + T * 0.46f, Z = -0.18f - T * 0.24f, Round = FMath::Sqrt(FMath::Max(1.f - T * T * T, 0.f));
				Front = FVector3f(0.62f - T * 0.16f + 0.05f * Round, Side * Y, Z);
				Behind = FVector3f(0.62f - T * 0.16f - 0.30f * Round, Side * Y, Z);
				Thick = 0.034f * (1.03f - T);
			});
			Fin(S, Loop, Steps, FVector3f::UpVector, 0.86f, [Side](float T, FVector3f& Front, FVector3f& Behind, float& Thick)
			{
				const float Y = T * 0.50f;
				Front = FVector3f(-1.245f - FMath::Pow(T, 1.35f) * 0.335f, Side * Y, 0.004f);
				Behind = FVector3f(-1.480f - FMath::Sin(FMath::Min(T * 1.25f, 1.f) * UE_HALF_PI) * 0.095f - T * T * 0.045f, Side * Y, 0.004f);
				Thick = 0.028f * (1.03f - T);
			});
		}
		S.Finish();
		return S;
	}

	float Lump(const FVector3f& P)
	{
		const int32 X = FMath::FloorToInt32(P.X), Y = FMath::FloorToInt32(P.Y), Z = FMath::FloorToInt32(P.Z);
		auto Ease = [](float T) { return T * T * T * (T * (T * 6 - 15) + 10); };
		const float U = Ease(P.X - X), V = Ease(P.Y - Y), W = Ease(P.Z - Z);
		auto H = [&](int32 A, int32 B, int32 C)
		{
			uint32 K = uint32(X + A) * 374761393u + uint32(Y + B) * 668265263u + uint32(Z + C) * 2246822519u;
			K = (K ^ (K >> 13)) * 1274126177u;
			return float((K ^ (K >> 16)) & 0xffffffu) / 16777215.f;
		};
		return FMath::Lerp(FMath::Lerp(FMath::Lerp(H(0, 0, 0), H(1, 0, 0), U), FMath::Lerp(H(0, 1, 0), H(1, 1, 0), U), V),
			FMath::Lerp(FMath::Lerp(H(0, 0, 1), H(1, 0, 1), U), FMath::Lerp(H(0, 1, 1), H(1, 1, 1), U), V), W);
	}

	/** A limb from one point to another, round, thinner as it goes */
	static void Limb(FShape& S, FVector3f A, FVector3f B, float Ra, float Rb, int32 Sides, int32 Steps, float Root, float Tip, FVector3f Bow = FVector3f::ZeroVector)
	{
		const FVector3f D = (B - A).GetSafeNormal(), X = (D ^ (FMath::Abs(D.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector)).GetSafeNormal(), Y = D ^ X;
		S.Sheet(Sides, Steps + 2, true, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			// The last ring closes it
			const float T = FMath::Min(float(L) / Steps, 1.f), R = L > Steps ? 0.001f : FMath::Lerp(Ra, Rb, T), K = UE_TWO_PI * C / Sides;
			P = FMath::Lerp(A, B, T) + Bow * (T * (1 - T) * 4) + (X * FMath::Cos(K) + Y * FMath::Sin(K)) * R + D * (L > Steps ? Rb * 0.5f : 0.f);
			UV = FVector2f(float(C) / Sides, FMath::Lerp(Root, Tip, T));
		});
	}

	FShape Ground()
	{
		FShape S;
		auto Up = [&S](int32 From)
		{
			const FIntVector F = S.Faces[From];
			if (((S.Points[F.Z] - S.Points[F.X]) ^ (S.Points[F.Y] - S.Points[F.X])).Z < 0) for (int32 I = From; I < S.Faces.Num(); I++) Swap(S.Faces[I].Y, S.Faces[I].Z);
		};
		auto Squares = [&S](int32 Count, float Size) { S.Sheet(Count + 1, Count + 1, false, [=](int32 C, int32 L, FVector3f& P, FVector2f& UV) { P = FVector3f((C - Count / 2) * Size, (L - Count / 2) * Size, 0); UV = FVector2f(C, L); }); };
		Squares(112, 2);
		Up(0);
		const int32 Far = S.Faces.Num();
		Squares(84, 8);
		Up(Far);
		// A hole in the coarse one where the fine one is
		for (int32 I = S.Faces.Num() - 1; I >= Far; I--)
		{
			const FVector3f Mid = (S.Points[S.Faces[I].X] + S.Points[S.Faces[I].Y] + S.Points[S.Faces[I].Z]) / 3;
			if (FMath::Max(FMath::Abs(Mid.X), FMath::Abs(Mid.Y)) < 112) S.Faces.RemoveAtSwap(I);
		}
		S.Normals.Init(FVector3f::UpVector, S.Points.Num());
		return S;
	}

	FShape Branch()
	{
		FShape S;
		FRandomStream Dice(7);
		TFunction<void(FVector3f, FVector3f, float, float, int32)> Grow = [&](FVector3f From, FVector3f Way, float Long, float Thick, int32 Left)
		{
			const FVector3f To = From + Way * Long;
			const float Root = (3 - Left) / 4.f;
			Limb(S, From, To, Thick, Thick * 0.72f, 6, 2, Root, Root + 0.25f, FVector3f(Dice.FRandRange(-0.05f, 0.05f), Dice.FRandRange(-0.05f, 0.05f), 0) * Long);
			if (!Left) return;
			const int32 Forks = Left == 3 ? 5 : Left == 2 ? 3 : 2;
			const float Turn = Dice.FRand() * UE_TWO_PI;
			for (int32 I = 0; I < Forks; I++)
			{
				const float A = Turn + UE_TWO_PI * I / Forks + Dice.FRandRange(-0.4f, 0.4f), Lie = 0.55f + Dice.FRand() * 0.35f;
				Grow(FMath::Lerp(From, To, 0.55f + 0.42f * Dice.FRand()), (Way * 0.55f + FVector3f(FMath::Cos(A) * Lie, FMath::Sin(A) * Lie, 0.42f)).GetSafeNormal(), Long * (0.72f + Dice.FRand() * 0.25f), Thick * 0.72f, Left - 1);
			}
		};
		Grow(FVector3f::ZeroVector, FVector3f::UpVector, 0.36f, 0.085f, 3);
		S.Finish();
		return S;
	}

	FShape Table()
	{
		FShape S;
		Limb(S, FVector3f::ZeroVector, FVector3f(0.04f, 0, 0.52f), 0.17f, 0.10f, 8, 3, 0, 0.5f);
		// A plate with a ragged rim, thin at the edge, in two tiers
		for (int32 Tier = 0; Tier < 2; Tier++)
		{
			const float Out = Tier ? 0.55f : 1.f, Up = Tier ? 0.76f : 0.52f, Off = Tier ? 0.22f : 0.f;
			S.Sheet(22, 8, true, [=](int32 C, int32 L, FVector3f& P, FVector2f& UV)
			{
				const float A = UE_TWO_PI * C / 22, T = L < 4 ? L / 3.5f : (7 - L) / 3.5f, R = FMath::Min(T, 1.f) * Out * (0.82f + 0.36f * Lump(FVector3f(FMath::Cos(A) * 2.4f + 9, FMath::Sin(A) * 2.4f, Tier * 7.f)));
				const float Z = Up + R * R * 0.13f + (L < 4 ? 0.028f : -0.035f * (1 - T));
				P = FVector3f(FMath::Cos(A) * R + Off, FMath::Sin(A) * R - Off * 0.6f, Z);
				UV = FVector2f(float(C) / 22, 0.5f + 0.5f * FMath::Min(T, 1.f));
			});
		}
		S.Finish();
		return S;
	}

	static FShape Boulder(int32 Around, int32 Up, float Rough, float Fine)
	{
		FShape S;
		S.Sheet(Around, Up + 1, true, [=](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const float A = UE_TWO_PI * C / Around, E = UE_PI * (float(L) / Up - 0.5f);
			const FVector3f D(FMath::Cos(A) * FMath::Cos(E), FMath::Sin(A) * FMath::Cos(E), FMath::Sin(E));
			P = D * (1 + Rough * (Lump(D * 1.7f + FVector3f(5)) - 0.5f) + Fine * (Lump(D * 4.6f + FVector3f(31)) - 0.5f));
			UV = FVector2f(float(C) / Around, 0.5f + 0.5f * D.Z);
		});
		S.Finish();
		return S;
	}
	FShape Brain() { return Boulder(24, 13, 0.16f, 0.05f); }
	FShape Rock() { return Boulder(26, 15, 0.75f, 0.30f); }

	FShape Tubes()
	{
		FShape S;
		FRandomStream Dice(23);
		for (int32 I = 0; I < 7; I++)
		{
			const float A = UE_TWO_PI * I / 7 + Dice.FRand(), Tall = 0.55f + Dice.FRand() * 0.75f, R = 0.085f + Dice.FRand() * 0.05f, Out = I ? 0.20f : 0.f;
			const FVector3f Foot(FMath::Cos(A) * Out, FMath::Sin(A) * Out, 0), Lean(FMath::Cos(A) * 0.22f, FMath::Sin(A) * 0.22f, 1);
			// Up the outside, over the lip and down inside
			S.Sheet(10, 7, true, [=](int32 C, int32 L, FVector3f& P, FVector2f& UV)
			{
				static const float High[] = { 0, 0.4f, 0.8f, 1, 1.02f, 0.97f, 0.6f }, Fat[] = { 0.72f, 0.92f, 1.0f, 1.18f, 1.06f, 0.84f, 0.6f };
				const float K = UE_TWO_PI * C / 10;
				P = Foot + Lean * (High[L] * Tall) + FVector3f(FMath::Cos(K), FMath::Sin(K), 0) * (R * Fat[L]);
				UV = FVector2f(float(C) / 10, L < 4 ? High[L] * 0.8f : L == 4 ? 0.9f : 1.f);
			});
		}
		S.Finish();
		return S;
	}

	FShape Fan()
	{
		FShape S;
		FRandomStream Dice(3);
		TFunction<void(FVector2f, float, float, float, int32)> Grow = [&](FVector2f From, float Lean, float Long, float Thick, int32 Left)
		{
			const FVector2f To = From + FVector2f(FMath::Sin(Lean), FMath::Cos(Lean)) * Long;
			auto On = [](const FVector2f& P) { return FVector3f(0.10f * FMath::Sin(P.X * 3.f), P.X, P.Y); };
			Limb(S, On(From), On(To), Thick, Thick * 0.75f, 4, 1, (4 - Left) / 5.f, (5 - Left) / 5.f);
			if (!Left) return;
			for (const float Side : { -1.f, 1.f }) Grow(FMath::Lerp(From, To, 0.72f + 0.26f * Dice.FRand()), Lean + Side * (0.30f + Dice.FRand() * 0.24f), Long * (0.74f + Dice.FRand() * 0.16f), Thick * 0.74f, Left - 1);
			if (Left > 1) Grow(To, Lean + Dice.FRandRange(-0.1f, 0.1f), Long * 0.8f, Thick * 0.8f, Left - 1);
		};
		Grow(FVector2f(0, 0), 0, 0.30f, 0.042f, 4);
		S.Finish();
		return S;
	}

	FShape Arch()
	{
		FShape S;
		S.Sheet(14, 35, true, [](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const float A = UE_PI * (float(L) / 34 * 1.16f - 0.08f), B = UE_TWO_PI * C / 14;
			const FVector3f D(0, FMath::Cos(A), FMath::Sin(A)), N = D * FMath::Cos(B) + FVector3f(FMath::Sin(B), 0, 0);
			const FVector3f Mid = D * (1 + 0.10f * (Lump(D * 2.3f) - 0.5f));
			// Thick at the foot, thin over the top
			const float R = (0.30f - 0.13f * FMath::Max(FMath::Sin(A), 0.f)) * (0.62f + 0.80f * Lump((Mid + N * 0.24f) * 3.4f + FVector3f(11)));
			P = Mid + N * R;
			UV = FVector2f(float(C) / 14, 0.5f + 0.5f * P.Z);
		});
		S.Finish();
		return S;
	}

	FShape Column()
	{
		FShape S;
		static const FVector2f Cut[] = { { 0.0f, 0.86f }, { 0.35f, 0.86f }, { 0.42f, 0.70f }, { 0.60f, 0.56f }, { 2.6f, 0.545f }, { 5.0f, 0.50f }, { 7.0f, 0.46f }, { 7.25f, 0.52f }, { 7.5f, 0.78f }, { 7.9f, 0.82f }, { 7.9f, 0.01f } };
		S.Sheet(24, UE_ARRAY_COUNT(Cut), true, [](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			// Fluted along the shaft only
			const float A = UE_TWO_PI * C / 24, R = Cut[L].Y * (L > 2 && L < 8 && (C & 1) ? 0.90f : 1.f) * (0.97f + 0.06f * Lump(FVector3f(FMath::Cos(A) * 2, FMath::Sin(A) * 2, Cut[L].X)));
			P = FVector3f(FMath::Cos(A) * R, FMath::Sin(A) * R, Cut[L].X);
			UV = FVector2f(float(C) / 24, Cut[L].X / 7.9f);
		});
		S.Finish();
		return S;
	}

	FShape Rib()
	{
		FShape S;
		S.Sheet(7, 15, true, [](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const float T = L / 14.f, A = FMath::Lerp(-UE_HALF_PI, 1.25f, T), B = UE_TWO_PI * C / 7, R = 0.052f * (1.05f - T * T) + 0.004f;
			const FVector3f D(0, FMath::Cos(A), FMath::Sin(A));
			P = FVector3f(0, D.Y * 0.80f, 1 + D.Z) + D * (FMath::Cos(B) * R) + FVector3f(FMath::Sin(B) * R * 1.5f, 0, 0);
			UV = FVector2f(float(C) / 7, T);
		});
		S.Finish();
		return S;
	}

	FShape Hull()
	{
		FShape S;
		auto Side = [](float X, float A)
		{
			// Full in the middle, sharp at the bow, square at the stern
			const float T = X / 14, Fat = FMath::Sqrt(FMath::Max(1 - FMath::Pow(FMath::Abs(T), T > 0 ? 2.2f : 5.f), 0.f)), Rise = 1.5f * T * T;
			return FVector3f(X, FMath::Sin(A) * 3.6f * Fat, 2.6f - FMath::Cos(A) * (2.6f - Rise * 0.4f) * FMath::Lerp(0.35f, 1.f, Fat) + Rise * 0.5f);
		};
		const int32 First = S.Faces.Num();
		S.Sheet(25, 41, false, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			P = Side((L / 40.f * 2 - 1) * 13.98f, (C / 24.f * 2 - 1) * 1.78f);
			UV = FVector2f(L / 40.f, C / 24.f);
		});
		// Years of holes in her
		for (int32 I = S.Faces.Num() - 1; I >= First; I--) if (Lump(S.Points[S.Faces[I].X] * 0.42f + FVector3f(3)) > 0.70f) S.Faces.RemoveAtSwap(I);
		// Her frames, and what is left of the deck beams
		for (int32 I = -6; I <= 6; I++)
		{
			FVector3f Was = Side(I * 1.9f, -1.86f);
			for (int32 K = 1; K <= 12; K++)
			{
				const FVector3f To = Side(I * 1.9f, FMath::Lerp(-1.86f, 1.86f, K / 12.f));
				Limb(S, Was, To, 0.14f, 0.14f, 4, 1, 0.5f, 0.5f);
				Was = To;
			}
			if (I & 1) Limb(S, Side(I * 1.9f, -1.7f), Side(I * 1.9f, 1.7f), 0.13f, 0.13f, 4, 1, 0.6f, 0.6f);
		}
		Limb(S, FVector3f(-13.9f, 0, 1.0f), FVector3f(15.4f, 0, 2.2f), 0.24f, 0.18f, 6, 6, 0.4f, 0.4f, FVector3f(0, 0, -1.6f));
		Limb(S, FVector3f(13.2f, 0, 3.4f), FVector3f(20.5f, 0, 5.6f), 0.20f, 0.07f, 6, 2, 0.4f, 0.4f);
		S.Finish();
		return S;
	}

	FShape Mast()
	{
		FShape S;
		Limb(S, FVector3f::ZeroVector, FVector3f(0, 0, 17), 0.30f, 0.12f, 8, 5, 0, 1);
		Limb(S, FVector3f(-4.4f, 0.2f, 11), FVector3f(4.4f, 0.2f, 11.4f), 0.13f, 0.09f, 6, 2, 0.5f, 0.5f);
		Limb(S, FVector3f(-3.0f, 0.15f, 14.6f), FVector3f(3.0f, 0.15f, 14.4f), 0.10f, 0.07f, 6, 2, 0.5f, 0.5f);
		// Her nest
		S.Sheet(12, 3, true, [](int32 C, int32 L, FVector3f& P, FVector2f& UV) { const float A = UE_TWO_PI * C / 12, R = L ? 0.95f : 0.35f; P = FVector3f(FMath::Cos(A) * R, FMath::Sin(A) * R, 12.6f + (L == 2 ? 0.9f : 0.f)); UV = FVector2f(float(C) / 12, 0.6f); });
		S.Finish();
		return S;
	}

	FShape Disc(int32 Around, int32 Out, float Inner, float Outer)
	{
		FShape S;
		S.Sheet(Around, Out + 1, true, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const float R = L == 0 ? 0.f : Inner * FMath::Pow(Outer / Inner, float(L - 1) / (Out - 1));
			const float A = UE_TWO_PI * (C + (L & 1) * 0.5f) / Around;
			P = FVector3f(FMath::Cos(A) * R, FMath::Sin(A) * R, 0);
			UV = FVector2f(R / Outer, float(C) / Around);
		});
		S.Normals.Init(FVector3f::UpVector, S.Points.Num());
		// Up is up, whichever way the rings were wound
		const FIntVector F = S.Faces.Last();
		if (((S.Points[F.Z] - S.Points[F.X]) ^ (S.Points[F.Y] - S.Points[F.X])).Z < 0) for (FIntVector& G : S.Faces) Swap(G.Y, G.Z);
		return S;
	}

	FShape Ball(int32 Around, int32 Up)
	{
		FShape S;
		S.Sheet(Around, Up + 1, true, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const float A = UE_TWO_PI * C / Around, E = UE_PI * (float(L) / Up - 0.5f);
			P = FVector3f(FMath::Cos(A) * FMath::Cos(E), FMath::Sin(A) * FMath::Cos(E), FMath::Sin(E));
			UV = FVector2f(float(C) / Around, float(L) / Up);
		});
		S.Normals = S.Points;
		return S;
	}

	FShape Torus(int32 Around, int32 Tube, float Thick)
	{
		FShape S;
		S.Sheet(Tube, Around + 1, true, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const float A = UE_TWO_PI * L / Around, B = UE_TWO_PI * C / Tube, R = 1 + FMath::Cos(B) * Thick;
			P = FVector3f(FMath::Sin(B) * Thick, FMath::Cos(A) * R, FMath::Sin(A) * R);
			UV = FVector2f(float(L) / Around, float(C) / Tube);
		});
		S.Finish();
		return S;
	}

	FShape Quad()
	{
		FShape S;
		S.Sheet(2, 2, false, [](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			P = FVector3f(0, C - 0.5f, L - 0.5f);
			UV = FVector2f(C, L);
		});
		S.Normals.Init(FVector3f::ForwardVector, 4);
		return S;
	}

	FShape Strip(int32 Up)
	{
		FShape S;
		S.Sheet(3, Up + 1, false, [Up](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			P = FVector3f(0, C * 0.5f - 0.5f, float(L) / Up);
			UV = FVector2f(C * 0.5f, float(L) / Up);
		});
		S.Normals.Init(FVector3f::ForwardVector, S.Points.Num());
		return S;
	}

	FShape Fish()
	{
		// Where along it, how wide, how tall
		static const FVector3f Cut[] = { { 0.20f, 0.004f, 0.006f }, { 0.15f, 0.020f, 0.036f }, { 0.05f, 0.030f, 0.062f }, { -0.06f, 0.022f, 0.052f }, { -0.15f, 0.008f, 0.020f }, { -0.19f, 0.004f, 0.014f }, { -0.26f, 0.001f, 0.062f } };
		FShape S;
		S.Sheet(6, UE_ARRAY_COUNT(Cut), true, [](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const float A = UE_TWO_PI * C / 6 + UE_HALF_PI;
			P = FVector3f(Cut[L].X, FMath::Cos(A) * Cut[L].Y, FMath::Sin(A) * Cut[L].Z);
			UV = FVector2f((0.20f - Cut[L].X) / 0.46f, 0.5f + 0.5f * FMath::Sin(A));
		});
		S.Finish();
		return S;
	}

	UTexture2D* Texture(UObject* Outer, TArray<FLinearColor> Pixels, int32 N, bool bClamp)
	{
		UTexture2D* Made = NewObject<UTexture2D>(Outer, NAME_None, RF_Transient);
		FTexturePlatformData* Data = new FTexturePlatformData();
		Data->SizeX = Data->SizeY = N;
		Data->PixelFormat = PF_FloatRGBA;
		for (int32 Size = N; Size >= 1; Size /= 2)
		{
			FTexture2DMipMap* Mip = new FTexture2DMipMap(Size, Size);
			Mip->BulkData.Lock(LOCK_READ_WRITE);
			FFloat16Color* To = reinterpret_cast<FFloat16Color*>(Mip->BulkData.Realloc(Size * Size * sizeof(FFloat16Color)));
			for (int32 I = 0; I < Size * Size; I++) To[I] = FFloat16Color(Pixels[I]);
			Mip->BulkData.Unlock();
			Data->Mips.Add(Mip);
			if (Size == 1) break;
			TArray<FLinearColor> Half;
			Half.SetNumUninitialized(Size * Size / 4);
			for (int32 Y = 0; Y < Size / 2; Y++) for (int32 X = 0; X < Size / 2; X++)
			{
				Half[Y * Size / 2 + X] = (Pixels[Y * 2 * Size + X * 2] + Pixels[Y * 2 * Size + X * 2 + 1] + Pixels[(Y * 2 + 1) * Size + X * 2] + Pixels[(Y * 2 + 1) * Size + X * 2 + 1]) * 0.25f;
			}
			Pixels = MoveTemp(Half);
		}
		Made->SetPlatformData(Data);
		Made->SRGB = false;
		Made->NeverStream = true;
		Made->Filter = TF_Trilinear;
		if (bClamp) Made->AddressX = Made->AddressY = TA_Clamp;
		Made->UpdateResource();
		return Made;
	}

	UTexture2D* Ripples(UObject* Outer, TArray<uint8>& Calm)
	{
		constexpr int32 N = 256;
		// A tile of water: waves that fit it a whole number of times, so its edges meet
		struct FTone { FVector2f K; float Phase, Size; };
		TArray<FTone> Tones;
		FRandomStream Dice(1992);
		for (int32 I = 0; I < 26; I++)
		{
			const float A = Dice.FRand() * UE_TWO_PI, F = 2.f + I * 0.42f;
			const FVector2f K(FMath::RoundToFloat(FMath::Cos(A) * F), FMath::RoundToFloat(FMath::Sin(A) * F));
			if (!K.IsZero()) Tones.Add({ K, Dice.FRand() * UE_TWO_PI, 1.f / FMath::Pow(K.Size(), 1.55f) });
		}
		TArray<FVector2f> Slope;
		TArray<float> Light, Soft;
		Slope.SetNumZeroed(N * N);
		Light.SetNumZeroed(N * N);
		Soft.SetNumZeroed(N * N);
		// Waves repeat along each axis, so their sines are looked up, not worked out 1.7 million times
		TArray<float> Wheel;
		Wheel.SetNumUninitialized(N);
		for (int32 I = 0; I < N; I++) Wheel[I] = FMath::Sin(UE_TWO_PI * I / N);
		for (const FTone& T : Tones)
		{
			const int32 Kx = FMath::RoundToInt32(T.K.X), Ky = FMath::RoundToInt32(T.K.Y), At = FMath::RoundToInt32(T.Phase / UE_TWO_PI * N);
			for (int32 Y = 0; Y < N; Y++) for (int32 X = 0; X < N; X++)
			{
				const int32 W = Kx * X + Ky * Y + At;
				Slope[Y * N + X] += T.K * (Wheel[(W + N / 4) & (N - 1)] * T.Size);
				Soft[Y * N + X] += Wheel[W & (N - 1)] * T.Size;
			}
		}
		// Light falls straight down, bends at the surface, and lands where the slope sends it
		// Each ray's slope is taken between the four around it: rays that share one land in rows, and the rows show
		constexpr int32 Rays = 3;
		for (int32 Y = 0; Y < N * Rays; Y++) for (int32 X = 0; X < N * Rays; X++)
		{
			const int32 X0 = X / Rays, Y0 = Y / Rays, X1 = (X0 + 1) & (N - 1), Y1 = (Y0 + 1) & (N - 1);
			const float Tx = float(X % Rays) / Rays, Ty = float(Y % Rays) / Rays;
			const FVector2f G = FMath::Lerp(FMath::Lerp(Slope[Y0 * N + X0], Slope[Y0 * N + X1], Tx), FMath::Lerp(Slope[Y1 * N + X0], Slope[Y1 * N + X1], Tx), Ty);
			const float U = float(X) / Rays - G.X * 7.2f, V = float(Y) / Rays - G.Y * 7.2f;
			const int32 Iu = FMath::FloorToInt32(U), Iv = FMath::FloorToInt32(V);
			const float Fu = U - Iu, Fv = V - Iv;
			auto Land = [&](int32 Dx, int32 Dy, float W) { Light[((Iv + Dy) & (N - 1)) * N + ((Iu + Dx) & (N - 1))] += W / (Rays * Rays); };
			Land(0, 0, (1 - Fu) * (1 - Fv));
			Land(1, 0, Fu * (1 - Fv));
			Land(0, 1, (1 - Fu) * Fv);
			Land(1, 1, Fu * Fv);
		}
		// Halves, not bytes: a mirror shows every step in its slope
		TArray<FLinearColor> Pixels;
		Pixels.SetNumUninitialized(N * N);
		for (int32 I = 0; I < N * N; I++)
		{
			Pixels[I] = FLinearColor(Slope[I].X * 0.075f + 0.5f, Slope[I].Y * 0.075f + 0.5f, Light[I] * 0.20f, Soft[I] * 0.30f + 0.5f).GetClamped();
		}
		Calm.SetNumUninitialized(N * N);
		for (int32 I = 0; I < N * N; I++) Calm[I] = uint8(FMath::RoundToInt32(Pixels[I].A * 255.f));
		return Texture(Outer, MoveTemp(Pixels), N);
	}
}
