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
	static const FStation Body[] = {
		{ 1.350f, 0.004f, -0.078f, -0.092f }, { 1.335f, 0.022f, -0.060f, -0.108f }, { 1.29f, 0.036f, -0.052f, -0.120f }, { 1.20f, 0.045f, -0.045f, -0.132f },
		{ 1.115f, 0.060f, -0.026f, -0.145f }, { 1.060f, 0.090f, 0.018f, -0.156f }, { 0.985f, 0.128f, 0.082f, -0.170f }, { 0.880f, 0.165f, 0.132f, -0.188f },
		{ 0.700f, 0.204f, 0.176f, -0.218f }, { 0.450f, 0.240f, 0.218f, -0.250f }, { 0.150f, 0.256f, 0.243f, -0.266f }, { -0.150f, 0.244f, 0.238f, -0.252f },
		{ -0.450f, 0.200f, 0.202f, -0.210f }, { -0.750f, 0.138f, 0.152f, -0.152f }, { -1.000f, 0.082f, 0.106f, -0.100f }, { -1.200f, 0.045f, 0.066f, -0.058f },
		{ -1.340f, 0.034f, 0.034f, -0.030f }, { -1.420f, 0.020f, 0.014f, -0.013f }, { -1.445f, 0.002f, 0.001f, -0.001f }
	};
	static float Smooth(float A, float B, float C, float D, float T)
	{
		return 0.5f * (2 * B + (C - A) * T + (2 * A - 5 * B + 4 * C - D) * T * T + (3 * B - A - 3 * C + D) * T * T * T);
	}
	static FStation BodyAt(float At)
	{
		const int32 N = UE_ARRAY_COUNT(Body), I = FMath::Clamp(FMath::FloorToInt32(At), 0, N - 2);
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

	FShape Dolphin(int32 Detail)
	{
		FShape S;
		const int32 Around = Detail ? 28 : 12, Along = Detail ? 55 : 19, Loop = Detail ? 12 : 6, Steps = Detail ? 9 : 4;
		S.Sheet(Around, Along, true, [&](int32 C, int32 L, FVector3f& P, FVector2f& UV)
		{
			const FStation B = BodyAt(float(L) / (Along - 1) * (UE_ARRAY_COUNT(Body) - 1));
			const float A = UE_TWO_PI * C / Around;
			P = FVector3f(B.X, FMath::Cos(A) * B.Wide, (B.Top + B.Bottom) * 0.5f + FMath::Sin(A) * (B.Top - B.Bottom) * 0.5f);
			UV = FVector2f(TailOf(B.X), 0.5f + 0.5f * FMath::Sin(A));
		});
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
		// Mips made by hand: the web has nothing that will make them later
		UTexture2D* Texture = NewObject<UTexture2D>(Outer, NAME_None, RF_Transient);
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
		Texture->SetPlatformData(Data);
		Texture->SRGB = false;
		Texture->NeverStream = true;
		Texture->Filter = TF_Trilinear;
		Texture->UpdateResource();
		return Texture;
	}
}
