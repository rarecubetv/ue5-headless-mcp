#include "PelagicShow.h"
#include "PelagicSea.h"
#include "PelagicShapes.h"
#include "PelagicSynth.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

using namespace Pelagic;

namespace
{
	constexpr double Gravity = 8.2, Cruise = 9.5, Fastest = 20;
	/** Where the locker's camera is, round from the nose */
	constexpr double LockerSide = 1.2;
	/** How long each part lasts, in beats, and a whole run in seconds */
	constexpr double PartBeats = 48, RunSeconds = PartBeats * MoodCount * 60 / UPelagicSynth::Bpm;
	FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float T) { return A + (B - A) * T; }
	double Ease(double Rate, double Dt) { return 1 - FMath::Exp(-Rate * Dt); }
	FVector Way(double Yaw, double Pitch) { return FVector(FMath::Cos(Yaw) * FMath::Cos(Pitch), FMath::Sin(Yaw) * FMath::Cos(Pitch), FMath::Sin(Pitch)); }
	double Wrap(double A) { return FMath::UnwindRadians(A); }
}

APelagicGameMode::APelagicGameMode()
{
	DefaultPawnClass = nullptr;
	HUDClass = nullptr;
}

void APelagicGameMode::StartPlay()
{
	Super::StartPlay();
	GetWorld()->SpawnActor<APelagicShow>();
}

APelagicShow::APelagicShow()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
	Camera->PostProcessSettings.bOverride_BloomIntensity = true;
	Camera->PostProcessSettings.BloomIntensity = 0.62f;
	Camera->PostProcessSettings.bOverride_BloomThreshold = true;
	Camera->PostProcessSettings.BloomThreshold = 0.9f;
	Camera->PostProcessSettings.bOverride_VignetteIntensity = true;
	Camera->PostProcessSettings.VignetteIntensity = 0.45f;
	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
	Sun->SetupAttachment(RootComponent);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->CastShadows = false;
	Synth = CreateDefaultSubobject<UPelagicSynth>(TEXT("Synth"));
}

UMaterialInstanceDynamic* APelagicShow::Dress(const TCHAR* Material)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Pelagic/%s.%s"), Material, Material));
	UMaterialInstanceDynamic* Made = UMaterialInstanceDynamic::Create(Base, this);
	Made->SetTextureParameterValue(TEXT("Ripples"), Ripples);
	return Made;
}

UStaticMeshComponent* APelagicShow::Still(const FShape& Shape, const TCHAR* Material, float Reach)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	UMaterialInterface* Skin = Dress(Material);
	C->SetStaticMesh(Shape.Make(this, Skin, Reach));
	C->SetMaterial(0, Skin);
	C->SetUsingAbsoluteLocation(true);
	C->SetupAttachment(RootComponent);
	C->RegisterComponent();
	return C;
}

UInstancedStaticMeshComponent* APelagicShow::Many(const FShape& Shape, const TCHAR* Material, int32 Floats, float Reach)
{
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	UMaterialInterface* Skin = Dress(Material);
	C->SetStaticMesh(Shape.Make(this, Skin, Reach));
	C->SetMaterial(0, Skin);
	C->SetNumCustomDataFloats(Floats);
	C->SetUsingAbsoluteLocation(true);
	C->SetupAttachment(RootComponent);
	C->RegisterComponent();
	return C;
}

void APelagicShow::BeginPlay()
{
	Super::BeginPlay();
	FWire::Open();
	Ripples = Pelagic::Ripples(this, Soft);
	Palette = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Pelagic/PC_Pelagic.PC_Pelagic"));

	const FShape Surface = Disc(168, 104, 0.7f, 3200.f);
	FShape Under = Surface;
	for (FIntVector& F : Under.Faces) Swap(F.Y, F.Z);
	Around.Add(Still(Surface, TEXT("M_Sea"), 4000));
	Around.Add(Still(Under, TEXT("M_SeaUnder"), 4000));
	Around.Add(Still(Disc(120, 64, 1.2f, 420.f), TEXT("M_Floor"), 4000));
	FShape Sky = Ball(32, 16);
	Sky.Finish(true);
	Dome = Still(Sky, TEXT("M_Sky"), 0);

	Pod = Many(Dolphin(1), TEXT("M_Dolphin"), 9, 6);
	Far = Many(Dolphin(0), TEXT("M_Dolphin"), 9, 6);
	Rings = Many(Torus(120, 10, 0.034f), TEXT("M_Ring"), 3, 0);
	Drops = Many(Quad(), TEXT("M_Drops"), 9, 4000);
	TArray<FTransform> Heap;
	Heap.Init(FTransform::Identity, MostDrops);
	Drops->AddInstances(Heap, false);

	auto Strew = [this](const FShape& Shape, const TCHAR* Material, int32 Count, TFunctionRef<void(int32, float*)> Fill)
	{
		UInstancedStaticMeshComponent* C = Many(Shape, Material, 4, 4000);
		TArray<FTransform> Where;
		Where.Init(FTransform::Identity, Count);
		C->AddInstances(Where, false);
		TArray<float> Data;
		Data.SetNumZeroed(Count * 4);
		for (int32 I = 0; I < Count; I++) Fill(I, &Data[I * 4]);
		C->SetCustomData(0, Count - 1, Data, true);
		Strewn.Add(C);
	};
	Strew(Quad(), TEXT("M_Snow"), 900, [this](int32, float* D) { for (int32 I = 0; I < 4; I++) D[I] = Dice.FRand(); });
	Strew(Strip(12), TEXT("M_Kelp"), 620, [this](int32, float* D) { D[0] = Dice.FRand(); D[1] = Dice.FRand(); D[2] = 6 + Dice.FRand() * 10; D[3] = Dice.FRand(); });
	Strew(Fish(), TEXT("M_Fish"), 640, [this](int32 I, float* D) { D[0] = I / 80; D[1] = Dice.FRand(); D[2] = Dice.FRand(); D[3] = Dice.FRand(); });

	for (FVector4& R : Ripple8) R = FVector4(0, 0, -99, 0);
	Lead.P = FVector(0, 0, -4);
	Restart(false);
	Eye = Lead.P + FVector(-9, 3, 1);
	Synth->Start();
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController()) Player->SetViewTarget(this);
}

double APelagicShow::Sea(const FVector& P) const
{
	return SeaLevel(FVector2D(P), Now, FMath::Lerp(Moods[Was].Swell, Moods[Mood].Swell, Blend));
}

void APelagicShow::Restart(bool bPlaying)
{
	bRun = bPlaying;
	Left = RunSeconds;
	Score = 0;
	Chain = Best = Taken = 0;
	PodSize = bPlaying ? 3 : 8;
	Course.Reset();
	Pen = Lead.P + Way(Yaw, 0) * 22;
	Pen.Z = -4;
	PenYaw = Yaw;
	Phrase = 0;
	if (bPlaying)
	{
		Was = Mood;
		Mood = 0;
		Blend = Was == 0 ? 1 : 0;
		MoodAt = Beat;
	}
}

// ---------------------------------------------------------------- the course

void APelagicShow::LayRings()
{
	Course.RemoveAll([this](const FRing& R) { return R.bDone && (R.Taken < 0 || Now - R.Taken > 0.6); });
	int32 Open = 0;
	for (const FRing& R : Course) Open += !R.bDone;
	auto Put = [this](const FVector& P, const FVector& Face, bool bInAir)
	{
		FRing& R = Course.AddDefaulted_GetRef();
		R.P = P;
		R.Face = Face.GetSafeNormal();
		R.bAir = bInAir;
		R.Size = bInAir ? 3.1f : 2.35f;
		R.Hue = FMath::Frac(0.52f + Hue++ * 0.031f);
	};
	// About two beats of swimming between one and the next
	constexpr double Gap = 12.6;
	while (Open < 7)
	{
		const int32 Before = Course.Num();
		const int32 Kind = Phrase % 6;
		const double Turn = Dice.FRandRange(-0.32, 0.32);
		if (Kind == 1 || Kind == 3 || Kind == 5)
		{
			// Down, up and out: over the top is on the beat if you kicked on it
			PenYaw += Turn * 0.6;
			const FVector D = Way(PenYaw, 0);
			Pen += D * Gap;
			Put(FVector(Pen.X, Pen.Y, -7.5), Way(PenYaw, 0.05), false);
			Pen += D * 8.5;
			Put(FVector(Pen.X, Pen.Y, -2.6), Way(PenYaw, 0.75), false);
			Pen += D * 15.5;
			Put(FVector(Pen.X, Pen.Y, 4.6 + (Kind == 5 ? 1.2 : 0)), D, true);
			Pen += D * 17.5;
			Put(FVector(Pen.X, Pen.Y, -3.4), Way(PenYaw, -0.6), false);
			Pen.Z = -6;
		}
		else if (Kind == 2)
		{
			// A corkscrew
			const FVector D = Way(PenYaw, 0), S(-D.Y, D.X, 0);
			for (int32 I = 0; I < 7; I++)
			{
				Pen += D * Gap * 0.72;
				const double A = I * 0.9;
				Put(FVector(Pen.X, Pen.Y, 0) + S * FMath::Sin(A) * 4.2 + FVector(0, 0, -8.5 + FMath::Cos(A) * 3.6), D + S * FMath::Cos(A) * 0.36 - FVector(0, 0, FMath::Sin(A) * 0.30), false);
			}
		}
		else
		{
			// Weave, deeper in the parts that are about the deep
			const double Floor = Mood == 3 ? -12 : Mood == 1 ? -10 : -7;
			for (int32 I = 0; I < 6; I++)
			{
				PenYaw += Turn + FMath::Sin(I * 1.25) * 0.24;
				const FVector D = Way(PenYaw, 0);
				Pen += D * Gap;
				Pen.Z = FMath::Lerp(-3.2, Floor, 0.5 - 0.5 * FMath::Cos(I * 1.05));
				Pen.Z = FMath::Max(Pen.Z, FloorLevel(FVector2D(Pen), Soft) + 4);
				Put(Pen, D, false);
			}
		}
		Phrase++;
		Open += Course.Num() - Before;
	}
}

void APelagicShow::TakeRings(const FVector& From)
{
	for (FRing& R : Course)
	{
		if (R.bDone) continue;
		// Only the next one counts
		const FVector A = From - R.P, B = Lead.P - R.P;
		const double Da = A | R.Face, Db = B | R.Face;
		// Over the water the ring leans towards where the leap is really going
		if (R.bAir && bAir && Db < 0)
		{
			const double T = -Db / FMath::Max(V | R.Face, 1.0);
			if (T < 1.6)
			{
				const FVector Will = Lead.P + V * T - FVector(0, 0, 0.5 * Gravity * T * T);
				const FVector To = Will - R.P;
				if (To.Size() < 8 && Will.Z > 1.2) R.P += To * 0.12;
			}
		}
		if (Da < 0 && Db >= 0)
		{
			const FVector Through = FMath::Lerp(A, B, Da / (Da - Db));
			R.bDone = true;
			if (Through.Size() < R.Size + 0.55)
			{
				R.Taken = Now;
				Chain++;
				Taken++;
				Best = FMath::Max(Best, Chain);
				Speed = FMath::Min(Speed + 1.1f, float(Fastest));
				Shake = FMath::Max(Shake, 0.12f);
				Pay(100);
				// Behind a menu there are no rings to see, so none are heard
				if (EMode(int32(FWire::Get(EIn::Mode))) != EMode::Idle)
				{
					Synth->Play(EPelagicSound::Ring, FMath::Min(Chain / 30.f, 1.f), 0);
					Sparks(R.P, V, 26, 5 + R.Size * 2);
				}
				FWire::Tell(ENews::Ring, float(Chain));
				const int32 Want = FMath::Min((bRun ? 3 : 8) + Chain / 8, MostPod);
				if (Want > PodSize)
				{
					PodSize = Want;
					FWire::Tell(ENews::Pod, float(PodSize));
					Synth->Play(EPelagicSound::Whistle, 1);
				}
			}
			else
			{
				if (Chain > 0 && bRun)
				{
					FWire::Tell(ENews::Miss, float(Chain));
					Synth->Play(EPelagicSound::Miss);
				}
				Chain = 0;
			}
		}
		else if (Db > 9) R.bDone = true;
		break;
	}
	const FRing* Next = Course.FindByPredicate([](const FRing& R) { return !R.bDone; });
	if (!bAir && Next && FVector::Dist(Next->P, Lead.P) > 62)
	{
		// Off exploring: the course comes along
		Course.Reset();
		Pen = Lead.P + Way(Yaw, 0) * 18;
		Pen.Z = FMath::Clamp(Lead.P.Z, -9.0, -3.0);
		PenYaw = Yaw;
		Chain = 0;
	}
	LayRings();
}

void APelagicShow::Pay(float Points)
{
	if (bRun) Score += Points * Times();
}

// ---------------------------------------------------------------- swimming

/** What the player wants, or what a dolphin with a good ear would do */
void APelagicShow::Steer(float Dt, float& X, float& Y, bool& bKick)
{
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	X = Y = 0;
	bKick = false;
	const FRing* Next = Course.FindByPredicate([](const FRing& R) { return !R.bDone; });
	float Ax = 0, Ay = 0, Near = 0;
	if (Next)
	{
		FVector To = Next->P - Lead.P;
		// Aim up through the last ring under water and let the leap do the rest
		if (Next->bAir) To = FVector(To.X, To.Y, To.Size2D() * 0.95);
		else To += Next->Face * FMath::Min(To.Size() * 0.12, 1.4) * ((To | Next->Face) > 0 ? 1 : -1);
		const double Ey = Wrap(FMath::Atan2(To.Y, To.X) - Yaw), Ep = FMath::Atan2(To.Z, To.Size2D()) - Pitch;
		Ax = FMath::Clamp(Ey * 2.6, -1.0, 1.0);
		Ay = FMath::Clamp(Ep * 2.8, -1.0, 1.0);
		Near = float(FMath::Clamp(1 - To.Size() / 34, 0.0, 1.0) * FMath::Clamp(1.5 - FMath::Abs(Ey) * 1.3, 0.0, 1.0));
	}
	const float K = FWire::Get(EIn::Kicks);
	if (Mode == EMode::Swim)
	{
		X = FMath::Clamp(FWire::Get(EIn::SteerX), -1.f, 1.f);
		Y = FMath::Clamp(FWire::Get(EIn::SteerY), -1.f, 1.f);
		// A nudge when the player is nearly there anyway. Full strength on touch, none when it is turned off.
		const float Help = FWire::Get(EIn::Assist) * Near * (bAir ? 0 : 1);
		X = FMath::Clamp(X + Ax * Help * (0.75f - 0.45f * FMath::Abs(X)), -1.f, 1.f);
		Y = FMath::Clamp(Y + Ay * Help * (0.75f - 0.45f * FMath::Abs(Y)), -1.f, 1.f);
		bKick = K != Kicks;
	}
	else if (Mode == EMode::Look)
	{
		// Round to where the light is behind the camera: the water past it is dark there, and every hide shows
		const FMood& M = Moods[Mood];
		X = float(FMath::Clamp(Wrap(M.Around - LockerSide - Yaw) * 0.6, -0.5, 0.5));
	}
	else
	{
		X = bAir ? 0 : Ax;
		Y = bAir ? (FMath::Fmod(double(Phrase), 2.0) < 1 && V.Z > -3 ? 0.9f : 0.f) : Ay;
		const bool bUp = Next && (Next->bAir || Next->Face.Z > 0.4);
		bKick = !bAir && Kicked > 0.3f && FMath::Frac(Beat) < 0.09 && Speed < (bUp ? 17.5f : 11.5f);
	}
	Kicks = K;
}

void APelagicShow::Swim(float Dt)
{
	float X, Y;
	bool bKick;
	Steer(Dt, X, Y, bKick);
	Kicked += Dt;
	Stun = FMath::Max(Stun - Dt, 0.f);
	if (bKick && Kicked > 0.16f)
	{
		// The nearest beat, early or late
		const double Off = FMath::Abs(FMath::Frac(Beat + 0.5) - 0.5);
		const bool bOn = Off < 0.17;
		const float Fresh = FMath::Clamp(Kicked / 0.42f, 0.25f, 1.f);
		Speed = FMath::Min(Speed + (bOn ? 5.4f : 3.4f) * Fresh, float(Fastest));
		Kicked = 0;
		Bubbles(Lead.P - Way(Yaw, Pitch) * 1.3, V, bOn ? 12 : 7);
		if (bOn && bRun)
		{
			Pay(25);
			FWire::Tell(ENews::OnBeat, float(Times() * 25));
		}
		Synth->Play(EPelagicSound::Splash, bOn ? 0.30f : 0.18f);
		if (bOn) Shake = FMath::Max(Shake, 0.10f);
	}
	const double Turn = 2.15 * (0.75 + 0.25 * FMath::Clamp(Speed / 14, 0.f, 1.f));
	Yaw = Wrap(Yaw + X * Turn * Dt);
	Pitch += Y * 2.05 * Dt;
	if (FMath::Abs(Y) < 0.05f) Pitch *= 1 - Ease(1.1, Dt);
	// Keep off the bottom
	const double Bed = FloorLevel(FVector2D(Lead.P), Soft) + 2.6;
	if (Lead.P.Z < Bed + 3) Pitch = FMath::Max(Pitch, FMath::Lerp(0.5, -0.5, FMath::Clamp((Lead.P.Z - Bed) / 3, 0.0, 1.0)));
	Pitch = FMath::Clamp(Pitch, -1.35, 1.35);
	Speed += (float(Cruise) * (Stun > 0 ? 0.55f : 1.f) - Speed) * float(Ease(0.42, Dt));
	const FVector D = Way(Yaw, Pitch);
	V = D * Speed;
	Lead.P += V * Dt;
	Lead.P.Z = FMath::Max(Lead.P.Z, Bed);
	Bank += (X * 0.85f - Bank) * float(Ease(6, Dt));
	Lead.Q = FQuat(FRotationMatrix::MakeFromX(D)) * FQuat(FVector::ForwardVector, Bank);
	// The tail works hardest just after a kick
	const float Push = FMath::Exp(-Kicked * 3.2f);
	Lead.Beat += ((0.34f + 0.05f * Speed * 0.4f + Push * 0.85f) - Lead.Beat) * float(Ease(9, Dt));
	Lead.Phase += Dt * (5.2f + Speed * 0.34f + Push * 7.f);
	Lead.Turn += (-X * 0.55f - Lead.Turn) * float(Ease(5, Dt));
	Lead.Dive += (-Y * 0.45f - Lead.Dive) * float(Ease(5, Dt));

	if (Lead.P.Z > Sea(Lead.P) + 0.15 && V.Z > 0)
	{
		bAir = true;
		V.Z *= 1.06;
		Flip = Spin = 0;
		Apex = 0;
		Splash(Lead.P, V, FMath::Clamp(Speed / 15, 0.4f, 1.3f));
		Synth->Play(EPelagicSound::Breach, FMath::Clamp(Speed / 16, 0.3f, 1.f));
		Synth->Play(EPelagicSound::Splash, FMath::Clamp(Speed / 18, 0.2f, 0.9f));
		if (Speed > 14 && bRun) FWire::Tell(ENews::Surge, Speed);
	}
}

void APelagicShow::Fly(float Dt)
{
	float X, Y;
	bool bKick;
	Steer(Dt, X, Y, bKick);
	V.Z -= Gravity * Dt;
	Lead.P += V * Dt;
	const double Up = Lead.P.Z - Sea(Lead.P);
	Apex = FMath::Max(Apex, float(Up));
	Yaw = FMath::Atan2(V.Y, V.X);
	Pitch = FMath::Atan2(V.Z, V.Size2D());
	Flip += Y * 8.2f * Dt;
	Spin += X * 9.5f * Dt;
	// Let go and it comes round by itself
	auto Settle = [Dt](float& A, float Hold)
	{
		if (FMath::Abs(Hold) < 0.1f) A += (FMath::RoundToFloat(A / UE_TWO_PI) * UE_TWO_PI - A) * float(Ease(5.5, Dt));
	};
	Settle(Flip, Y);
	Settle(Spin, X);
	Lead.Q = FQuat(FRotationMatrix::MakeFromX(Way(Yaw, Pitch))) * FQuat(FVector::RightVector, -Flip) * FQuat(FVector::ForwardVector, Spin + Bank);
	Bank *= 1 - float(Ease(2, Dt));
	Lead.Beat += (0.16f - Lead.Beat) * float(Ease(4, Dt));
	Lead.Phase += Dt * 7;
	Lead.Turn *= 1 - float(Ease(4, Dt));
	Lead.Dive += (float(FMath::Clamp(-V.Z * 0.05, -0.5, 0.5)) - Lead.Dive) * float(Ease(4, Dt));
	if (Up < 0 && V.Z < 0)
	{
		bAir = false;
		const float Off = FMath::Abs(Flip - FMath::RoundToFloat(Flip / UE_TWO_PI) * UE_TWO_PI);
		const int32 Flips = FMath::RoundToInt32(FMath::Abs(Flip) / UE_TWO_PI), Rolls = FMath::RoundToInt32(FMath::Abs(Spin) / UE_TWO_PI);
		const bool bClean = Off < 0.8f;
		Speed = FMath::Min(float(V.Size()), float(Fastest));
		if (bRun && Apex > 1)
		{
			Pay(Apex * 20);
			FWire::Tell(ENews::Leap, Apex);
		}
		if (bClean)
		{
			Speed = FMath::Min(Speed + 1.5f + Flips * 1.5f, float(Fastest));
			if (Flips && bRun) { Pay(300.f * Flips); FWire::Tell(ENews::Flip, float(Flips)); }
			if (Rolls && bRun) { Pay(150.f * Rolls); FWire::Tell(ENews::Roll, float(Rolls)); }
			if (Apex > 2 && bRun) FWire::Tell(ENews::Clean, Apex);
		}
		else
		{
			Speed *= 0.5f;
			Stun = 0.8f;
			Shake = FMath::Max(Shake, 0.8f);
			if (bRun) FWire::Tell(ENews::Flat, Apex);
		}
		Splash(Lead.P, V, bClean ? FMath::Clamp(Apex / 6, 0.35f, 1.2f) : 1.6f);
		Bubbles(Lead.P, V * 0.6, 40);
		Shake = FMath::Max(Shake, FMath::Clamp(Apex * 0.05f, 0.05f, 0.4f));
		Synth->Play(EPelagicSound::Splash, FMath::Clamp(Apex / 6 + (bClean ? 0 : 0.5f), 0.35f, 1.f));
	}
}

// ---------------------------------------------------------------- the pod

void APelagicShow::Follow()
{
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	TArray<FTransform, TInlineAllocator<MostPod>> Near;
	TArray<float, TInlineAllocator<MostPod * 9>> Data;
	const int32 Guests = FMath::Clamp(int32(FWire::Get(EIn::Guests)), 0, 11);
	const int32 Shown = Mode == EMode::Look ? 1 : FMath::Min(PodSize, MostPod);
	auto Dress = [&](const FBody& B, float Hide, float Seed)
	{
		// The mesh is turned by the instance, and the shader needs the same turn to bend it
		Near.Add(FTransform(B.Q, B.P * 100));
		High = FMath::Max(High, B.P.Z);
		Middle += (B.P - Middle) / Near.Num();
		Data.Append({ B.Phase, B.Beat, B.Turn, B.Dive, FMath::FloorToFloat(Hide) + 0.05f + 0.9f * FMath::Frac(Seed), float(B.Q.X), float(B.Q.Y), float(B.Q.Z), float(B.Q.W) });
	};
	High = Lead.P.Z;
	Middle = Lead.P;
	// The old skin until the flash, the new one while it clears, then whatever is worn
	const double Since = Now - RevealAt;
	Dress(Lead, Since < 1.15 ? RevealWas : Since < 2.2 ? FWire::Get(EIn::RevealHide) : FWire::Get(EIn::Hide), 0.37f);
	for (int32 I = 1; I < Shown; I++)
	{
		// Each keeps its own distance behind and to the side, and does what the lead did when it was there
		const double Late = 0.22 + I * 0.115 + 0.03 * FMath::Sin(Now * 0.4 + I);
		const double At = FMath::Max(double(PathAt) - Late * 60, 1.0);
		const int64 K = FMath::FloorToInt64(At);
		const FBody &A = Path[(K - 1) & (Trail - 1)], &B = Path[K & (Trail - 1)];
		FBody F = B;
		const double T = At - K;
		F.P = FMath::Lerp(A.P, B.P, T);
		F.Q = FQuat::Slerp(A.Q, B.Q, T);
		const float Side = (I & 1 ? 1.f : -1.f) * (1.5f + (I / 2) * 0.95f) + 0.35f * FMath::Sin(float(Now) * 0.6f + I * 2.1f);
		const FVector D = F.Q.GetForwardVector(), S = FVector(-D.Y, D.X, 0).GetSafeNormal();
		F.P += S * Side + FVector(0, 0, FMath::Sin(Now * 0.8 + I * 1.7) * 0.4 - 0.25);
		F.Phase += I * 1.9f;
		const bool bUnder = F.P.Z < Sea(F.P);
		if (bUnder != bWet[I])
		{
			bWet[I] = bUnder;
			if (PathAt > 90 && FVector::DistSquared(F.P, Eye) < 3600) Splash(F.P, FVector(D * Speed), 0.42f);
		}
		const bool bGuest = I <= Guests;
		Dress(F, bGuest ? FWire::Get(EIn::Guest, (I - 1) * 2) : (I == 5 ? 3.f : 0.f), bGuest ? FWire::Get(EIn::Guest, (I - 1) * 2 + 1) : I * 0.173f);
	}
	if (Pod->GetInstanceCount() != Near.Num())
	{
		Pod->ClearInstances();
		Pod->AddInstances(TArray<FTransform>(Near), false);
	}
	else Pod->BatchUpdateInstancesTransforms(0, MakeArrayView(Near), false, false, true);
	Pod->SetCustomData(0, Near.Num() - 1, MakeArrayView(Data), true);

	// Another pod, a long way off, for the horizon
	TArray<FTransform, TInlineAllocator<8>> Off;
	TArray<float, TInlineAllocator<72>> OffData;
	for (int32 I = 0; I < 7; I++)
	{
		const double T = Now * 0.62 + I * 0.55, Arc = FMath::Frac(T / 3.1) * 3.1 - 1.55;
		const FVector Mid = FVector(FMath::GridSnap(Lead.P.X, 160.0) + 62, FMath::GridSnap(Lead.P.Y, 160.0) + 48 + I * 3.4, 0);
		FBody B;
		B.P = Mid + FVector(FMath::Fmod(Now * 7 + I * 4, 160.0) - 80, 0, 2.6 - Arc * Arc * 2.9);
		B.Q = FQuat(FRotationMatrix::MakeFromX(FVector(7, 0, -Arc * 4.4)));
		B.Phase = float(Now * 8 + I);
		Off.Add(FTransform(B.Q, B.P * 100));
		OffData.Append({ B.Phase, 0.3f, 0, float(Arc) * 0.2f, 0.05f, float(B.Q.X), float(B.Q.Y), float(B.Q.Z), float(B.Q.W) });
	}
	if (!Far->GetInstanceCount()) Far->AddInstances(TArray<FTransform>(Off), false);
	else Far->BatchUpdateInstancesTransforms(0, MakeArrayView(Off), false, false, true);
	Far->SetCustomData(0, Off.Num() - 1, MakeArrayView(OffData), true);
}

// ---------------------------------------------------------------- spray

void APelagicShow::Drop(const FVector& From, const FVector& Speed3, float Size, float Kind)
{
	const float Data[9] = { float(From.X), float(From.Y), float(From.Z), float(Now), float(Speed3.X), float(Speed3.Y), float(Speed3.Z), Size, Kind };
	Drops->SetCustomData(NextDrop, MakeArrayView(Data), false);
	NextDrop = (NextDrop + 1) % MostDrops;
}

void APelagicShow::Splash(const FVector& At, const FVector& Going, float Size)
{
	const FVector Top(At.X, At.Y, Sea(At));
	const int32 Count = FMath::RoundToInt32(190 * FMath::Min(Size, 1.4f));
	for (int32 I = 0; I < Count; I++)
	{
		// A crown, leaning the way it was going, and a column up the middle
		const float A = Dice.FRand() * UE_TWO_PI, Up = FMath::Pow(Dice.FRand(), 0.7f);
		const float Out = I % 3 ? 1.6f + Dice.FRand() * 2.6f : 0.5f * Dice.FRand();
		const FVector S = FVector(FMath::Cos(A) * Out, FMath::Sin(A) * Out, (I % 3 ? 2.2f + Up * 4.2f : 3.5f + Up * 5.5f)) * FMath::Sqrt(Size) + FVector(Going.X, Going.Y, 0) * (0.16 + 0.22 * Dice.FRand());
		// One in five is mist, which hangs. The rest are drops, which are thrown.
		const float Wide = I % 5 ? 0.022f + FMath::Pow(Dice.FRand(), 3.f) * 0.075f : 0.45f + Dice.FRand() * 0.6f;
		Drop(Top + FVector(FMath::Cos(A), FMath::Sin(A), 0) * 0.35 * Size, S * (I % 5 ? 1.0 : 0.55), Wide * (0.7f + Size * 0.4f), 0);
	}
	Ripple(Top, FMath::Min(Size, 1.3f));
}

void APelagicShow::Bubbles(const FVector& At, const FVector& Going, int32 Count)
{
	for (int32 I = 0; I < Count; I++)
	{
		const FVector P = At + Dice.GetUnitVector() * 0.3;
		if (P.Z < Sea(P) - 0.3) Drop(P, Going * (0.10 + 0.4 * Dice.FRand()) + Dice.GetUnitVector() * 1.3, 0.035f + Dice.FRand() * Dice.FRand() * 0.16f, 1);
	}
}

void APelagicShow::Sparks(const FVector& At, const FVector& Going, int32 Count, float Speed1)
{
	for (int32 I = 0; I < Count; I++) Drop(At, Going * 0.55 + Dice.GetUnitVector() * Speed1 * (0.5 + Dice.FRand()), 0.12f + Dice.FRand() * 0.22f, 2);
}

void APelagicShow::Ripple(const FVector& At, float Size)
{
	Ripple8[NextRipple] = FVector4(At.X, At.Y, Now, Size);
	NextRipple = (NextRipple + 1) % 8;
}

// ---------------------------------------------------------------- the camera

void APelagicShow::Look(float Dt)
{
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	const FVector Flat = Way(Yaw, 0), Side(-Flat.Y, Flat.X, 0);
	const double Top = Sea(Lead.P);
	FVector To, At = Lead.P;
	double Rate = 5, Turn = 9;
	float Wide = 74;
	const float Aside = FWire::Get(EIn::Aside);
	bool bCut = bSnap;
	bSnap = false;
	if (Mode == EMode::Look)
	{
		// One dolphin, close, with room beside it for the locker
		const double A = Yaw + LockerSide + 0.35 * FMath::Sin(Now * 0.22);
		Wide = 62;
		Rate = 14;
		Turn = 16;
		// Further back when there is no panel beside it: that is a narrow screen, and it should fit from nose to tail
		To = Lead.P + FVector(FMath::Cos(A), FMath::Sin(A), 0.10) * (Aside > 1 ? 4.4 : Aside < -1 ? 10.0 : 5.6);
		At = Lead.P + FVector(-FMath::Sin(A), FMath::Cos(A), 0) * (FMath::Max(Aside, 0.f) * 0.08);
		if (Aside < 1)
		{
			// In the middle, so make up for how far the camera trails
			To += V / Rate;
			At += V / Turn;
			// The panel is under it on a phone held upright, so look low and it stands high
			At.Z += Aside * 0.14;
		}
	}
	else if (Mode == EMode::Demo || Mode == EMode::Idle)
	{
		const bool bUp = bAir || Pitch > 0.45;
		// It has gone back in: a moment for the splash, then after it
		if (bAir) Landed = Now;
		if (Shot == 2 && !bUp && Now - Landed > 0.75) ShotUntil = 0;
		if (Now > ShotUntil || (bUp && Shot != 2))
		{
			// Cut on the beat, and to a view that has the leap in it
			if (bUp || Shot == 2 || FMath::Frac(Beat) < 0.12)
			{
				const int32 Old = Shot;
				do Shot = bUp ? 2 : Dice.RandRange(0, 5);
				while (!bUp && (Shot == Old || Shot == 2));
				ShotUntil = Now + (bUp ? 6 : 4.14 + 2.07 * Dice.RandRange(0, 1));
				bCut = Shot != Old;
			}
		}
		switch (Shot)
		{
		case 1: // Alongside
			To = Lead.P + Side * 4.6 + Flat * 1.4 + FVector(0, 0, 0.5);
			At = Lead.P - Flat * 0.6;
			Rate = 6;
			break;
		case 2: // Low on the water, waiting for it to come out
		{
			// Off to one side of the middle of the leap: right under it, it would go over the top of the picture
			To = bCut ? Lead.P + Flat * 11 + Side * 18 : Eye;
			To.Z = Sea(To) + 1.5;
			// Half way up to it, and wide enough for both it and the water it left
			const FVector Pack = FMath::Lerp(Lead.P, Middle, 0.5);
			const double Away = FVector::Dist2D(Pack, To), Up = FMath::Max(FMath::Atan2(FMath::Max(Lead.P.Z, High) - To.Z, Away), 0.05);
			At = FVector(Pack.X, Pack.Y, To.Z + Away * FMath::Tan(Up * 0.5));
			Rate = 60;
			Turn = 14;
			Wide = FMath::Clamp(float(FMath::RadiansToDegrees(2 * FMath::Atan(FMath::Tan(Up * 0.5 + 0.16) * 1.78))), 46.f, 96.f);
			break;
		}
		case 3: // In front, looking back at the pod
			To = Lead.P + Flat * 5.6 - Side * 1.5 + FVector(0, 0, 0.7);
			At = Lead.P - Flat * 2.5;
			Rate = 8;
			break;
		case 4: // From below, against the light
			To = Lead.P + Flat * 3.5 + Side * 3.2;
			To.Z = FMath::Min(Lead.P.Z, Top) - 5.2;
			At = Lead.P + FVector(0, 0, 0.4);
			Rate = 4;
			Wide = 92;
			break;
		case 5: // Round and round
		{
			const double A = Now * 0.45;
			To = Lead.P + FVector(FMath::Cos(A) * 6.5, FMath::Sin(A) * 6.5, 1.8);
			break;
		}
		default:
			To = Lead.P - Way(Yaw, Pitch * 0.6) * 6.4 + FVector(0, 0, 1.5);
			At = Lead.P + Flat * 4;
			break;
		}
	}
	else
	{
		// Close and a little above, so its back shows and not only its tail. In a turn, on the side it leans towards.
		To = Lead.P - Way(Yaw, Pitch * 0.55) * 3.5 + Side * (Bank * 0.9) + FVector(0, 0, 1.45);
		At = Lead.P + Way(Yaw, Pitch * 0.8) * 5.0 + FVector(0, 0, 0.15);
		Rate = 7;
		if (bAir)
		{
			// Stay by the water and watch it go over. A big leap would leave the picture, so then go up after it.
			const double Up = Lead.P.Z - Top;
			To = Lead.P - Flat * (4.9 + FMath::Max(Up, 0.0) * 0.25);
			To.Z = Top + FMath::Max(FMath::Clamp(Up * 0.42, 0.9, 3.2), Up - 4.5);
			At = Lead.P + Flat * 2.2;
			At.Z = Top + FMath::Max(Up * 0.58, Up - 1.5);
			Rate = 6;
		}
		Wide = 66 + FMath::Clamp(Speed - 9, 0.f, 11.f) * 2.0f;
	}
	// Held upright, a phone shows a narrow slice of this
	if (Aside < -1 && Mode != EMode::Look) Wide = FMath::Min(Wide * 1.2f, 104.f);
	if (bCut || FVector::DistSquared(Eye, To) > 2500)
	{
		Eye = To;
		Aim = At;
		Zoom = Wide;
	}
	Eye += (To - Eye) * Ease(Rate, Dt);
	Aim += (At - Aim) * Ease(Turn, Dt);
	Zoom += (Wide - Zoom) * float(Ease(3, Dt));
	// Never half in and half out: the waterline would cut the picture
	FVector Out = Eye;
	Out.Z = FMath::Max(Out.Z, FloorLevel(FVector2D(Out), Soft) + 0.8);
	const double Line = Sea(Out);
	if (FMath::Abs(Out.Z - Line) < 0.42) Out.Z = Line + (Out.Z >= Line ? 0.42 : -0.42);
	const float Rattle = Shake * FWire::Get(EIn::Shake) * (FWire::Get(EIn::Calm) > 0.5f ? 0.25f : 1.f);
	Shake *= 1 - float(Ease(5, Dt));
	Out += FVector(FMath::Sin(Now * 47), FMath::Sin(Now * 53 + 1), FMath::Sin(Now * 61 + 2)) * Rattle * 0.14;
	Lean += ((Mode == EMode::Swim ? -Bank * 0.10f : 0.f) - Lean) * float(Ease(4, Dt));
	FRotator Face = (Aim - Out).Rotation();
	Beside += ((Mode == EMode::Idle ? FMath::Max(Aside, 0.f) : 0.f) - Beside) * float(Ease(3, Dt));
	Face.Yaw -= Beside;
	Face.Roll = FMath::RadiansToDegrees(Lean) + FMath::Sin(Now * 43) * Rattle * 1.4;
	Camera->SetWorldLocationAndRotation(Out * 100, Face);
	Camera->SetFieldOfView(Zoom);
	Eye.Z = FMath::Max(Eye.Z, Out.Z - 1.0);
	Aim.Z = Aim.Z;

	// What moves with the eye. The dome is as far as the sea is wide.
	const FVector Snap(FMath::GridSnap(Out.X, 0.5) * 100, FMath::GridSnap(Out.Y, 0.5) * 100, 0);
	for (UStaticMeshComponent* C : Around) C->SetWorldLocation(Snap);
	Dome->SetWorldLocationAndRotation(Out * 100, FQuat::Identity);
	Dome->SetWorldScale3D(FVector(3100));
	Synth->Under = Out.Z < Line ? 1.f : 0.f;

	if (UMaterialParameterCollectionInstance* P = GetWorld()->GetParameterCollectionInstance(Palette))
	{
		const FMood &A = Moods[Was], &B = Moods[Mood];
		const float T = FMath::SmoothStep(0.f, 1.f, Blend);
		auto Num = [T](float X, float Y) { return FMath::Lerp(X, Y, T); };
		// The sun goes the short way round
		const float Turned = A.Around + float(Wrap(B.Around - A.Around)) * T, Height = Num(A.Up, B.Up);
		FVector S(FMath::Cos(Turned) * FMath::Sqrt(1 - Height * Height), FMath::Sin(Turned) * FMath::Sqrt(1 - Height * Height), Height);
		const FLinearColor Light = Mix(A.Sun, B.Sun, T);
		const float Quiet = FWire::Get(EIn::Calm) > 0.5f ? 0.3f : 1.f;
		const FLinearColor Values[] = {
			FLinearColor(float(Now), Pulse * Quiet, Energy, Num(A.Swell, B.Swell)),
			FLinearColor(float(S.X), float(S.Y), float(S.Z), Num(A.SunSize, B.SunSize)),
			FLinearColor(Light.R, Light.G, Light.B, Num(A.Night, B.Night)),
			Mix(A.Zenith, B.Zenith, T),
			FLinearColor(Num(A.Horizon.R, B.Horizon.R), Num(A.Horizon.G, B.Horizon.G), Num(A.Horizon.B, B.Horizon.B), Num(A.Neon, B.Neon)),
			Mix(A.Deep, B.Deep, T), Mix(A.Shallow, B.Shallow, T), Mix(A.Absorb, B.Absorb, T),
			FLinearColor(float(Lead.P.X), float(Lead.P.Y), float(Lead.P.Z), Speed)
		};
		static const FName Names[] = { "P0", "P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8", "P9", "P10", "P11", "P12", "P13", "P14", "P15", "P16", "P17" };
		for (int32 I = 0; I < 9; I++) P->SetVectorParameterValue(Names[I], Values[I]);
		for (int32 I = 0; I < 8; I++) P->SetVectorParameterValue(Names[9 + I], FLinearColor(float(Ripple8[I].X), float(Ripple8[I].Y), float(Ripple8[I].Z), float(Ripple8[I].W)));
		P->SetVectorParameterValue(Names[17], FLinearColor(float(Out.X), float(Out.Y), float(Out.Z), Num(A.Rays, B.Rays)));
		Sun->SetWorldRotation((-S).Rotation());
		const float Most = FMath::Max3(Light.R, Light.G, Light.B);
		Sun->SetLightColor(Light / Most);
		Sun->SetIntensity(Most);
	}
}

/** Rings, then what the page wants to know */
void APelagicShow::Paint(float Dt)
{
	TArray<FTransform, TInlineAllocator<24>> Where;
	TArray<float, TInlineAllocator<72>> Data;
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	int32 Waiting = 0;
	if (Mode != EMode::Look && Mode != EMode::Idle) for (const FRing& R : Course)
	{
		if (Where.Num() >= 24 || (R.bDone && R.Taken < 0)) continue;
		const float State = R.bDone ? 2.f : FMath::Min(Waiting++, 1);
		const float Size = R.Size * (R.bDone ? 1 + float(Now - R.Taken) * 1.9f : State == 0 ? 1 + Pulse * 0.05f : 0.94f);
		Where.Add(FTransform(FQuat(FRotationMatrix::MakeFromX(R.Face)), R.P * 100, FVector(Size)));
		Data.Append({ R.Hue, State, float(R.Taken) });
	}
	if (Rings->GetInstanceCount() != Where.Num())
	{
		Rings->ClearInstances();
		if (Where.Num()) Rings->AddInstances(TArray<FTransform>(Where), false);
	}
	else if (Where.Num()) Rings->BatchUpdateInstancesTransforms(0, MakeArrayView(Where), false, false, true);
	if (Where.Num()) Rings->SetCustomData(0, Where.Num() - 1, MakeArrayView(Data), true);
	Drops->MarkRenderInstancesDirty();

	FWire::Set(EOut::Beat, float(FMath::Fmod(Beat, 4096.0)));
	FWire::Set(EOut::Mood, float(Mood));
	FWire::Set(EOut::Score, float(Score));
	FWire::Set(EOut::Chain, float(Chain));
	FWire::Set(EOut::Best, float(Best));
	FWire::Set(EOut::Left, float(Left));
	FWire::Set(EOut::Speed, Speed);
	FWire::Set(EOut::Height, float(Lead.P.Z));
	FWire::Set(EOut::Pod, float(PodSize));
	FWire::Set(EOut::Rings, float(Taken));
	FWire::Set(EOut::Running, bRun ? 1.f : 0.f);
	FWire::Set(EOut::Fps, Fps);
	FWire::Set(EOut::Scale, Scale);
	FWire::Set(EOut::Air, bAir ? 1.f : 0.f);
	FWire::Set(EOut::Ready, 1);
}

void APelagicShow::Tick(float Real)
{
	Super::Tick(Real);
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	const float Dt = Mode == EMode::Hold ? 0.f : FMath::Min(Real, 0.05f);

	// Give up sharpness before smoothness, a step at a time
	Fps += (1.f / FMath::Max(Real, 0.001f) - Fps) * float(Ease(1.5, Real));
	// Slow is under 45 a second, so a 50 Hz screen is not taken for a slow computer
	const bool bLate = Real > 1.f / 45;
	Slow = FMath::Clamp(Slow + (bLate ? Real : -Real * 0.6f), 0.f, 3.f);
	Easy = bLate ? FMath::Max(Easy - 1, 0.f) : Easy + Real;
	Raised += Real;
	ScaleHold -= Real;
	const float Ceiling = FWire::Get(EIn::Quality) < 0.5f ? 70.f : FWire::Get(EIn::Quality) < 1.5f ? 85.f : 100.f;
	float Want = FMath::Min(Scale, Ceiling);
	if (ScaleHold < 0 && Slow > 1.4f && Want > 50)
	{
		// Straight after a step up, that was one too many: do not try it again
		if (Raised < 10) Fits = Want - 10;
		Want = FMath::Max(Want - 10, 50.f);
		Slow = Easy = 0;
		ScaleHold = 3;
	}
	else if (Easy > 12 && Want < FMath::Min(Ceiling, Fits))
	{
		// It was only a rough patch, such as loading. Take some sharpness back.
		Want = FMath::Min(Want + 10, FMath::Min(Ceiling, Fits));
		Slow = Easy = Raised = 0;
		ScaleHold = 1;
	}
	if (Want != Scale || ScaleHold > 90)
	{
		Scale = Want;
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) Var->Set(Scale, ECVF_SetByGameOverride);
	}

	Synth->Music = FWire::Get(EIn::Music);
	Synth->Effects = FWire::Get(EIn::Effects);
	Synth->bHush = Mode == EMode::Hold;
	if (FWire::Get(EIn::Sounds) != Sounds)
	{
		Sounds = FWire::Get(EIn::Sounds);
		Synth->Play(EPelagicSound(FMath::Clamp(int32(FWire::Get(EIn::SoundKind)), 0, int32(EPelagicSound::Win))));
	}
	if (FWire::Get(EIn::Runs) != Runs)
	{
		Runs = FWire::Get(EIn::Runs);
		Restart(Mode == EMode::Swim);
	}
	else if (bRun && (Mode == EMode::Demo || Mode == EMode::Idle)) Restart(false);
	if (FWire::Get(EIn::Reveals) != Reveals)
	{
		Reveals = FWire::Get(EIn::Reveals);
		RevealWas = FWire::Get(EIn::Hide);
		RevealAt = Now;
		Synth->Play(EPelagicSound::Open);
	}

	// Our own clock runs the show, and leans towards the band's while there is one to hear
	Now += Dt;
	if (Mode != EMode::Hold)
	{
		Beat += Dt * UPelagicSynth::Bpm / 60;
		const double Band = Synth->Beats;
		if (Band > 0)
		{
			const double Off = FMath::Frac(Band - Beat + 0.5) - 0.5;
			Beat += Off * Ease(FMath::Abs(Off) > 0.2 ? 8 : 2.5, Dt);
		}
	}
	Pulse = float(FMath::Pow(1 - FMath::Frac(Beat), 3.0));

	if ((Mode == EMode::Look) != bPosing)
	{
		// In and out of the locker is a cut, so the dolphin can be turned to the light at once
		bPosing = Mode == EMode::Look;
		bSnap = true;
		ShotUntil = 0;
		if (bPosing)
		{
			bAir = false;
			Flip = Spin = Bank = 0;
			Pitch = 0;
			Yaw = Moods[Mood].Around - LockerSide;
			V = Way(Yaw, 0) * Speed;
			Lead.P.Z = -4.5;
		}
	}

	if (Dt > 0)
	{
		if (const int32 Pick = int32(FWire::Get(EIn::Part)); Pick != Picked)
		{
			// Asked for by name, so it cuts straight there
			Picked = Pick;
			Was = Mood = FMath::Clamp(Pick % 10 - 1, 0, MoodCount - 1);
			Blend = 1;
			MoodAt = Beat;
			ShotUntil = 0;
		}
		if (Beat - MoodAt >= PartBeats && Mode != EMode::Look && !(bRun && Mood == MoodCount - 1))
		{
			Was = Mood;
			Mood = (Mood + 1) % MoodCount;
			Blend = 0;
			MoodAt += PartBeats;
			if (Beat - MoodAt > PartBeats) MoodAt = Beat;
			FWire::Tell(ENews::Mood, float(Mood));
		}
		Blend = FMath::Min(Blend + Dt / 4.2f, 1.f);
		const float Hot = bRun ? 0.36f + FMath::Min(Chain, 24) * 0.027f : 0.32f + 0.6f * FMath::Clamp(float((Beat - MoodAt) / 24), 0.f, 1.f);
		Energy += ((Mode == EMode::Look ? 0.25f : Hot) - Energy) * float(Ease(1.2, Dt));
		Synth->Energy = Energy;
		Synth->Mood = Mood;

		// Small steps, so a slow frame swims the same line as a fast one
		for (float Rest = Dt; Rest > 0.0001f; Rest -= 1.f / 120)
		{
			const float Step = FMath::Min(Rest, 1.f / 120);
			const FVector From = Lead.P;
			if (bAir) Fly(Step);
			else Swim(Step);
			if (Mode != EMode::Look) TakeRings(From);
			else Pitch += (FMath::Clamp((-3.2 - Lead.P.Z) * 0.2, -0.4, 0.4) - Pitch) * Ease(3, Step);
		}
		for (PathTime += Dt; PathTime >= 1.0 / 60; PathTime -= 1.0 / 60) Path[++PathAt & (Trail - 1)] = Lead;
		if (!bAir && Speed > 14 && Dice.FRand() < Dt * 30) Bubbles(Lead.P - Way(Yaw, Pitch) * 1.4, V * 0.4, 1);
		const double Since = Now - RevealAt;
		if (Since < 1.15 && Dice.FRand() < Dt * 60) Sparks(Lead.P + Dice.GetUnitVector() * 1.4, V, 3, 0.8f);
		if (Since >= 1.15 && Since - Dt < 1.15)
		{
			Sparks(Lead.P, V, 90, 7);
			Bubbles(Lead.P, V, 40);
			Shake = 0.5f;
			Synth->Play(EPelagicSound::Win);
		}
		if (bRun)
		{
			Left -= Dt;
			if (Left <= 0)
			{
				Left = 0;
				bRun = false;
				FWire::Tell(ENews::Over, float(Score));
				Synth->Play(EPelagicSound::Win);
			}
		}
	}
	Look(Dt);
	Follow();
	Paint(Dt);
}
