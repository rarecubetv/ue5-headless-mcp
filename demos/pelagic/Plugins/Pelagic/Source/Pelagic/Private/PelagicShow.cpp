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
	constexpr double Gravity = 8.2, Fastest = 23;
	/** Where the locker's camera is, round from the nose */
	constexpr double LockerSide = 1.2;
	FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float T) { return A + (B - A) * T; }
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
	Made->SetTextureParameterValue(TEXT("Land"), Shore);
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
	Shore = Land.Build(this);
	Palette = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Pelagic/PC_Pelagic.PC_Pelagic"));

	const FShape Surface = Disc(168, 104, 0.7f, 3200.f);
	FShape Under = Surface;
	for (FIntVector& F : Under.Faces) Swap(F.Y, F.Z);
	Around.Add(Still(Surface, TEXT("M_Sea"), 4000));
	Around.Add(Still(Under, TEXT("M_SeaUnder"), 4000));
	Seabed = Still(Ground(), TEXT("M_Floor"), 4000);
	FShape Sky = Ball(32, 16);
	Sky.Finish(true);
	Dome = Still(Sky, TEXT("M_Sky"), 0);

	Pod = Many(Dolphin(1), TEXT("M_Dolphin"), 9, 6);
	Horizon = Many(Dolphin(0), TEXT("M_Dolphin"), 9, 6);
	Hunting = Many(Orca(), TEXT("M_Dolphin"), 9, 14);
	FShape (*const Makes[PropCount])() = { Branch, Table, Brain, Tubes, Fan, Rock, Arch, Column, Rib, Hull, Mast };
	for (int32 I = 0; I < PropCount; I++)
	{
		Set.Add(Many(Makes[I](), TEXT("M_Reef"), 2, 0));
		SetFrom[I] = FVector(1e6);
	}
	Rings = Many(Torus(120, 10, 0.034f), TEXT("M_Ring"), 3, 0);
	Drops = Many(Quad(), TEXT("M_Drops"), 9, 4000);
	TArray<FTransform> Heap;
	Heap.Init(FTransform::Identity, MostDrops);
	Drops->AddInstances(Heap, false);
	Stock();
	Shoal = Many(Pelagic::Fish(), TEXT("M_Fish"), 5, 4);
	TArray<FTransform> Tank;
	Tank.Init(FTransform::Identity, Fish.Num());
	Shoal->AddInstances(Tank, false);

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
	Strew(Strip(12), TEXT("M_Kelp"), 1300, [this](int32, float* D) { D[0] = Dice.FRand(); D[1] = Dice.FRand(); D[2] = 7 + Dice.FRand() * 13; D[3] = Dice.FRand(); });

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
	Chain = Best = Taken = Eaten = Beaten = Fed = Found = Pearls = Wave = 0;
	Health = 5;
	ChainLeft = Rest = Stop = Free = 0;
	Rush = 0.5f;
	Here = -1;
	CineUntil = -1;
	Lock = Dash = {};
	Orcas.Reset();
	PodSize = bPlaying ? 4 : 8;
	Course.Reset();
	if (bPlaying)
	{
		// Every day starts at home, and it is a cut
		Lead.P = FVector(-14, -6, -5);
		Yaw = 0.38;
		Pitch = 0;
		Speed = 11;
		V = Way(Yaw, 0) * Speed;
		bAir = false;
		Flip = Spin = Bank = Twirl = 0;
		for (int32 I = 0; I < Trail; I++) { Path[I] = Lead; PathV[I] = V; }
		for (FMate& M : Mates) M.bIn = false;
		for (FFish& F : Fish) F.Back = 0;
		SafeUntil = Now + 3;
		bSnap = true;
		LayTrail();
		Was = Mood;
		Mood = 0;
		Blend = Was == 0 ? 1 : 0;
		MoodAt = Beat;
	}
	Pen = Lead.P + Way(Yaw, 0) * 22;
	Pen.Z = -4;
	PenYaw = Yaw;
	Phrase = 0;
}

// ---------------------------------------------------------------- the course

/** While somebody plays: a few, a long way apart, from each place to the next. Take them or leave them. */
void APelagicShow::LayTrail()
{
	for (int32 I = 0; I < PlaceCount; I++)
	{
		const FPlace &A = Places[Tour[I]], &B = Places[Tour[(I + 1) % PlaceCount]];
		const FVector From(A.X, A.Y, 0), To(B.X, B.Y, 0), D = (To - From).GetSafeNormal(), S(-D.Y, D.X, 0);
		const double Long = FVector::Dist(From, To);
		const int32 Count = FMath::Max(FMath::RoundToInt32(Long / 56), 2);
		for (int32 K = 0; K < Count; K++)
		{
			const double T = (K + 0.5) / Count;
			FRing R;
			R.P = FMath::Lerp(From, To, T) + S * FMath::Sin(T * UE_DOUBLE_TWO_PI + I) * 9;
			R.bAir = K == Count / 2;
			R.P.Z = R.bAir ? 4.8 : FMath::Max(-6.0 - 4.0 * FMath::Sin(K * 2.1 + I), Land.At(FVector2D(R.P)) + 5);
			R.Face = D;
			R.Size = R.bAir ? 3.8f : 3.1f;
			R.Hue = FMath::Frac(0.52f + I * 0.09f);
			Land.Clear(R.P, R.Size + 1);
			Course.Add(R);
		}
	}
}

/** The one to swim for: in the show, the next in line. In a day, the nearest one ahead. */
const APelagicShow::FRing* APelagicShow::NextRing() const
{
	if (!bRun) return Course.FindByPredicate([](const FRing& R) { return !R.bDone; });
	const FRing* Found2 = nullptr;
	double Least = 46 * 46;
	const FVector D = Way(Yaw, Pitch);
	for (const FRing& R : Course)
	{
		const FVector To = R.P - Lead.P;
		if (!R.bDone && To.SizeSquared() < Least && (To | D) > To.Size() * 0.75) { Least = To.SizeSquared(); Found2 = &R; }
	}
	return Found2;
}

void APelagicShow::LayRings()
{
	if (bRun) return;
	Course.RemoveAll([this](const FRing& R) { return R.bDone && (R.Taken < 0 || Now - R.Taken > 0.6); });
	int32 Open = 0;
	for (const FRing& R : Course) Open += !R.bDone;
	auto Put = [this](const FVector& P, const FVector& Face, bool bInAir)
	{
		FRing& R = Course.AddDefaulted_GetRef();
		R.P = P;
		if (!bInAir) Land.Clear(R.P, 3.4);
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
		// Round all the places in turn, so the show is a tour
		if (FVector2D::Distance(FVector2D(Pen), FVector2D(Places[Tour[Leg]].X, Places[Tour[Leg]].Y)) < 34) Leg = (Leg + 1) % PlaceCount;
		const FPlace& Next = Places[Tour[Leg]];
		const double Turn = FMath::Clamp(Wrap(FMath::Atan2(Next.Y - Pen.Y, Next.X - Pen.X) - PenYaw) * 0.5, -0.42, 0.42) + Dice.FRandRange(-0.10, 0.10);
		if (Kind == 1 || Kind == 3 || Kind == 5)
		{
			// Down, up and out: over the top is on the beat if you kicked on it
			PenYaw += Turn;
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
			const double Floor = Mood == 3 ? -16 : -11;
			for (int32 I = 0; I < 6; I++)
			{
				PenYaw += Turn * 0.45 + FMath::Sin(I * 1.25) * 0.24;
				const FVector D = Way(PenYaw, 0);
				Pen += D * Gap;
				Pen.Z = FMath::Lerp(-3.2, Floor, 0.5 - 0.5 * FMath::Cos(I * 1.05));
				Pen.Z = FMath::Max(Pen.Z, Land.At(FVector2D(Pen)) + 6);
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
		const FVector A = From - R.P, B = Lead.P - R.P;
		if (bRun && B.SizeSquared() > 900) continue;
		const double Da = A | R.Face, Db = B | R.Face;
		// Over the water the ring leans towards where the leap is really going
		if (R.bAir && bAir && Db < 0)
		{
			const double T = -Db / FMath::Max(V | R.Face, 1.0);
			if (T > 0 && T < 1.6)
			{
				const FVector Will = Lead.P + V * T - FVector(0, 0, 0.5 * Gravity * T * T);
				const FVector To = Will - R.P;
				if (To.Size() < 8 && Will.Z > 1.2) R.P += To * 0.12;
			}
		}
		// In a day they can be taken from either side
		if ((Da < 0 && Db >= 0) || (bRun && Da > 0 && Db <= 0))
		{
			const FVector Through = FMath::Lerp(A, B, Da / (Da - Db));
			const bool bGot = Through.Size() < R.Size + 0.55;
			if (!bRun || bGot) R.bDone = true;
			if (bGot)
			{
				R.Taken = Now;
				Taken++;
				Speed = FMath::Min(Speed + (bRun ? 5.f : 1.1f), float(Fastest));
				Shake = FMath::Max(Shake, 0.14f);
				Punch = FMath::Max(Punch, bRun ? 6.f : 0.f);
				if (bRun) Act(R.bAir ? 300 : 150, 0.14f);
				else Chain++;
				// Behind a menu there are no rings to see, so none are heard
				if (EMode(int32(FWire::Get(EIn::Mode))) != EMode::Idle)
				{
					Synth->Play(EPelagicSound::Ring, FMath::Min(Chain / 30.f, 1.f), 0);
					Sparks(R.P, V, 34, 5 + R.Size * 2);
				}
				FWire::Tell(ENews::Ring, float(Taken));
			}
		}
		else if (!bRun && Db > 9) R.bDone = true;
		// In the show only the next one counts
		if (!bRun) break;
	}
	if (bRun) return;
	const FRing* Next = NextRing();
	if (!bAir && Next && FVector::Dist(Next->P, Lead.P) > 62)
	{
		Course.Reset();
		Pen = Lead.P + Way(Yaw, 0) * 18;
		Pen.Z = FMath::Clamp(Lead.P.Z, -9.0, -3.0);
		PenYaw = Yaw;
	}
	LayRings();
}

/** What is here, and has anyone been before */
void APelagicShow::Explore()
{
	int32 At = -1;
	for (int32 I = 0; I < PlaceCount; I++) if (FVector2D::Distance(FVector2D(Lead.P), FVector2D(Places[I].X, Places[I].Y)) < Places[I].Wide * 0.72) At = I;
	if (At >= 0 && At != Here)
	{
		const bool bNew = !(Found >> At & 1);
		Found |= 1 << At;
		if (bNew && Now - SafeUntil > -2.9)
		{
			Act(500, 0.25f);
			PodSize = FMath::Min(PodSize + 1, int32(MostPod));
		}
		if (bNew) Synth->Play(EPelagicSound::Found);
		FWire::Tell(ENews::Place, float(At + (bNew ? 100 : 0)));
	}
	if (At >= 0 || Here >= 0) Here = At;
	for (int32 I = 0; I < PlaceCount; I++)
	{
		if (Pearls >> I & 1) continue;
		const FVector& P = Land.Pearls[I];
		const double Off = FVector::DistSquared(P, Lead.P);
		// A thread of bubbles gives each one away
		if (Off < 85 * 85 && FMath::Frac(Now * 1.6 + I * 0.37) < 0.028) Bubbles(P, FVector(0, 0, 1.5), 2);
		if (Off > 2.6 * 2.6) continue;
		Pearls |= 1 << I;
		Act(1000, 1);
		Health = FMath::Min(Health + 1, 5);
		Sparks(P, V * 0.3, 80, 7, 3);
		Sparks(P, V * 0.3, 40, 5, 2.13f);
		Ping(P, 2.6f, 0.13f);
		Punch = 9;
		Free = 0.5f;
		Synth->Play(EPelagicSound::Win);
		FWire::Tell(ENews::Pearl, float(FMath::CountBits(Pearls)));
	}
	if (Lead.P.Size2D() > Shelf - 20 && Now - EdgeAt > 14)
	{
		EdgeAt = Now;
		FWire::Tell(ENews::Edge);
	}
}

// ---------------------------------------------------------------- swimming

/** What the player wants, or what a dolphin with a good ear would do */
void APelagicShow::Steer(float Dt, float& X, float& Y, bool& bKick)
{
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	X = Y = 0;
	bKick = false;
	const FRing* Next = NextRing();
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
		WantX = X;
		WantY = Y;
		// Past the shelf the current has you, a little at first
		if (const double Out = Lead.P.Size2D() - Shelf; Out > 0 && !bAir) X = float(FMath::Lerp(double(X), FMath::Clamp(Wrap(FMath::Atan2(-Lead.P.Y, -Lead.P.X) - Yaw) * 2, -1.0, 1.0), FMath::Clamp(Out / 40, 0.0, 1.0)));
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
	if (bKick && Lock.Kind && !Dash.Kind && Kicked > 0.08f && Playing())
	{
		// Something is lined up, so go and get it
		const bool bOn = FMath::Abs(FMath::Frac(Beat + 0.5) - 0.5) < 0.17;
		Dash = Lock;
		DashFor = 0;
		Kicked = 0;
		Speed = FMath::Max(Speed, bOn ? 30.f : 25.f);
		Bubbles(Lead.P - Way(Yaw, Pitch) * 1.3, V * 0.3, 16);
		Synth->Play(EPelagicSound::Dash);
		Punch = FMath::Max(Punch, 7.f);
		if (bOn) { Rush = FMath::Min(Rush + 0.03f, 1.f); FWire::Tell(ENews::OnBeat); }
		FWire::Tell(ENews::Dash, float(Dash.Kind));
	}
	else if (bKick && Kicked > 0.16f && !Dash.Kind)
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
			Rush = FMath::Min(Rush + 0.02f, 1.f);
			FWire::Tell(ENews::OnBeat);
		}
		Synth->Play(EPelagicSound::Splash, bOn ? 0.30f : 0.18f);
		if (bOn) Shake = FMath::Max(Shake, 0.10f);
	}
	// In slow time you turn quicker than the sea does: that is what it is for
	const float Nimble = FMath::Pow(FMath::Max(Pace, 0.1f), -0.5f);
	const double Turn = Nimble * 2.15 * (0.75 + 0.25 * FMath::Clamp(Speed / 14, 0.f, 1.f));
	Yaw = Wrap(Yaw + X * Turn * Dt);
	Pitch += Y * 2.05 * Nimble * Dt;
	if (Dash.Kind) DashAt(Dt);
	if (FMath::Abs(Y) < 0.05f) Pitch *= 1 - Ease(1.1, Dt);
	// Keep off the bottom
	const double Bed = Land.At(FVector2D(Lead.P)) + 1.5;
	if (Lead.P.Z < Bed + 3 && !Dash.Kind) Pitch = FMath::Max(Pitch, FMath::Lerp(0.5, -0.5, FMath::Clamp((Lead.P.Z - Bed) / 3, 0.0, 1.0)));
	Pitch = FMath::Clamp(Pitch, -1.35, 1.35);
	// Lean hard into a turn and you lose way, so the turn is tighter
	const float Hard = Playing() && !Dash.Kind ? FMath::Square(FMath::Min(FMath::Sqrt(X * X + Y * Y), 1.f)) : 0.f;
	Speed += ((bRun ? 11.5f - 3.5f * Hard : 9.5f) * (Stun > 0 ? 0.55f : 1.f) - Speed) * float(Ease(Speed > Fastest ? 1.6 : 0.42 + 0.7 * Hard, Dt));
	const FVector D = Way(Yaw, Pitch);
	V = D * Speed;
	Lead.P += V * Dt;
	if (const FVector Off = Land.Clear(Lead.P, 0.75); !Off.IsNearlyZero())
	{
		// Slide along whatever that was
		const FVector N = Off.GetSafeNormal();
		const double Into = D | N;
		if (Into < -0.7 && Speed > 15 && Playing())
		{
			Shake = FMath::Max(Shake, 0.5f);
			Bubbles(Lead.P, FVector::ZeroVector, 16);
			Synth->Play(EPelagicSound::Hit, 0.25f);
			Speed *= 0.7f;
		}
		const FVector Slid = (D - N * FMath::Min(Into, 0.0) * 1.15).GetSafeNormal();
		Yaw = Wrap(Yaw + Wrap(FMath::Atan2(Slid.Y, Slid.X) - Yaw) * Ease(14, Dt));
		Pitch += (FMath::Asin(FMath::Clamp(Slid.Z, -0.98, 0.98)) - Pitch) * Ease(14, Dt);
	}
	Lead.P.Z = FMath::Max(Lead.P.Z, Bed);
	Twirl *= 1 - float(Ease(5.5, Dt));
	Bank += (X * 0.85f - Bank) * float(Ease(6, Dt));
	Lead.Q = FQuat(FRotationMatrix::MakeFromX(D)) * FQuat(FVector::ForwardVector, Bank + Twirl);
	// The tail works hardest just after a kick
	const float Push = FMath::Exp(-Kicked * 3.2f);
	Lead.Beat += ((0.34f + 0.05f * Speed * 0.4f + Push * 0.85f) - Lead.Beat) * float(Ease(9, Dt));
	Lead.Phase += Dt * (5.2f + Speed * 0.34f + Push * 7.f);
	Lead.Turn += (-X * 0.55f - Lead.Turn) * float(Ease(5, Dt));
	Lead.Dive += (-Y * 0.45f - Lead.Dive) * float(Ease(5, Dt));

	if (Lead.P.Z > Sea(Lead.P) + 0.15 && V.Z > 0)
	{
		bAir = true;
		Dash = {};
		V.Z *= bRun ? 1.16 : 1.06;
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
	const float Nimble = FMath::Pow(FMath::Max(Pace, 0.1f), -0.4f);
	// The last moment is hers: she straightens up for the water, and makes it unless she was nearly upside down
	const bool bLanding = V.Z < 0 && (V.Z + FMath::Sqrt(V.Z * V.Z + 2 * Gravity * FMath::Max(Up, 0.0))) / Gravity < 0.36;
	if (bLanding) X = Y = 0;
	Flip += Y * 8.2f * Nimble * Dt;
	Spin += X * 9.5f * Nimble * Dt;
	// Let go and it comes round by itself
	auto Settle = [Dt, bLanding](float& A, float Hold)
	{
		if (FMath::Abs(Hold) < 0.1f) A += (FMath::RoundToFloat(A / UE_TWO_PI) * UE_TWO_PI - A) * float(Ease(bLanding ? 3.2 : 5.5, Dt));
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
		const bool bClean = Off < 0.95f;
		Speed = FMath::Min(float(V.Size()), float(Fastest));
		if (bRun && Apex > 1)
		{
			if (Apex > 3) Act(Apex * 25, FMath::Min(Apex * 0.012f, 0.12f));
			FWire::Tell(ENews::Leap, Apex);
		}
		if (bClean)
		{
			Speed = FMath::Min(Speed + 1.5f + Flips * 1.5f, float(Fastest));
			// Both at once is one trick, and worth more than the two apart
			if (bRun && (Flips || Rolls))
			{
				Act((300.f * Flips + 200.f * Rolls) * (Flips && Rolls ? 1.6f : 1.f), FMath::Min(0.12f * (Flips + Rolls), 0.5f));
				FWire::Tell(ENews::Flip, float((Flip < 0 ? 100 : 0) + FMath::Min(Flips, 9) * 10 + FMath::Min(Rolls, 9)));
				Ping(FVector(Lead.P.X, Lead.P.Y, Sea(Lead.P) + 0.3), 2.2f + Flips, 0.55f);
				Punch = 8;
			}
			if (Apex > 2 && bRun) FWire::Tell(ENews::Clean, Apex);
		}
		else
		{
			Speed *= 0.5f;
			Stun = 0.8f;
			Shake = FMath::Max(Shake, 0.8f);
			Chain /= 2;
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
		const bool bGuest = I <= Guests;
		Dress(Mates[I].B, bGuest ? FWire::Get(EIn::Guest, (I - 1) * 2) : (I == 5 ? 3.f : 0.f), bGuest ? FWire::Get(EIn::Guest, (I - 1) * 2 + 1) : I * 0.173f);
	}
	if (Pod->GetInstanceCount() != Near.Num())
	{
		Pod->ClearInstances();
		Pod->AddInstances(TArray<FTransform>(Near), false);
	}
	else Pod->BatchUpdateInstancesTransforms(0, MakeArrayView(Near), false, false, true);
	Pod->SetCustomData(0, Near.Num() - 1, MakeArrayView(Data), true);

	// The hunters. 10 and up is an orca's skin, and one more while it is reeling from a blow.
	TArray<FTransform, TInlineAllocator<4>> Hunters;
	TArray<float, TInlineAllocator<36>> HuntersData;
	for (const FWhale& W : Orcas)
	{
		const FBody& B = W.B;
		Hunters.Add(FTransform(B.Q, B.P * 100));
		HuntersData.Append({ B.Phase, B.Beat, B.Turn, B.Dive, (W.bOld ? 12.f : 10.f) + (W.Flash > 0 ? 1.f : 0.f) + 0.4f, float(B.Q.X), float(B.Q.Y), float(B.Q.Z), float(B.Q.W) });
	}
	if (Hunting->GetInstanceCount() != Hunters.Num())
	{
		Hunting->ClearInstances();
		if (Hunters.Num()) Hunting->AddInstances(TArray<FTransform>(Hunters), false);
	}
	else if (Hunters.Num()) Hunting->BatchUpdateInstancesTransforms(0, MakeArrayView(Hunters), false, false, true);
	if (Hunters.Num()) Hunting->SetCustomData(0, Hunters.Num() - 1, MakeArrayView(HuntersData), true);

	// Every fish there is
	TArray<FTransform> Swarm;
	TArray<float> SwarmData;
	Swarm.Reserve(Fish.Num());
	SwarmData.Reserve(Fish.Num() * 5);
	for (const FFish& F : Fish)
	{
		const FSchool& S = Shoals[F.School];
		Swarm.Add(FTransform(F.P * 100));
		SwarmData.Append({ F.Yaw, F.Pitch, F.Phase, S.bNear ? F.Size : 0.f, S.Kind + 0.05f + F.Seed * 0.9f });
	}
	Shoal->BatchUpdateInstancesTransforms(0, MakeArrayView(Swarm), false, false, true);
	Shoal->SetCustomData(0, Swarm.Num() - 1, MakeArrayView(SwarmData), true);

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
	if (!Horizon->GetInstanceCount()) Horizon->AddInstances(TArray<FTransform>(Off), false);
	else Horizon->BatchUpdateInstancesTransforms(0, MakeArrayView(Off), false, false, true);
	Horizon->SetCustomData(0, Off.Num() - 1, MakeArrayView(OffData), true);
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

void APelagicShow::Sparks(const FVector& At, const FVector& Going, int32 Count, float Speed1, float Kind)
{
	for (int32 I = 0; I < Count; I++) Drop(At, Going * 0.55 + Dice.GetUnitVector() * Speed1 * (0.5 + Dice.FRand()), 0.12f + Dice.FRand() * 0.22f, Kind);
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
	const bool bCine = Awake < CineUntil && bRun;
	if (bCine)
	{
		// From the side, going slowly round, close enough to count the bubbles
		const double T = 1 - (CineUntil - Awake) / 1.9, A = CineTurn + T * 0.75;
		// It is the orca's exit as much as your blow, so keep hold of both and back off as they part
		if (Orcas.Num()) CineAt = Orcas[FMath::Min(CineWho, Orcas.Num() - 1)].B.P;
		const FVector Mid = FMath::Lerp(CineAt, Lead.P, 0.5);
		const double Back = FMath::Clamp(FVector::Dist(CineAt, Lead.P) * 0.85 + 5.5, 9.0, 17.0);
		To = Mid + FVector(FMath::Cos(A), FMath::Sin(A), 0) * Back + FVector(0, 0, 0.6 - T * 1.6);
		At = Mid;
		Wide = 56;
		Rate = 30;
		Turn = 20;
		bWasCine = true;
	}
	else if (Mode == EMode::Look)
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
		if (bWasCine) { bCut = true; bWasCine = false; }
		To = Lead.P - Way(Yaw, Pitch * 0.55) * (Pace < 0.6f ? 3.5 : 4.2) + Side * (Bank * 0.9) + FVector(0, 0, 1.55);
		At = Lead.P + Way(Yaw, Pitch * 0.8) * 6.0 + FVector(0, 0, 0.15);
		Rate = Dash.Kind ? 11 : 7;
		// A fight is two animals, so keep both in the picture
		const FWhale* Foe = nullptr;
		double Least = 26;
		for (const FWhale& W : Orcas) if (const double D = FVector::Dist(W.B.P, Lead.P); W.Doing != EDoing::Leave && D < Least) { Least = D; Foe = &W; }
		if (Foe && !bAir)
		{
			const FVector Off = Foe->B.P - Lead.P;
			const double Ahead = FMath::Clamp((Off.GetSafeNormal() | Flat) * 1.4 + 0.5, 0.0, 1.0);
			At = FMath::Lerp(At, Lead.P + Off.GetClampedToMaxSize(11), 0.34 * Ahead);
			To -= Flat * 1.1;
		}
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
		Wide = 70 + FMath::Clamp(Speed - 11, 0.f, 16.f) * 1.35f - (Pace < 0.6f ? 7.f : 0.f);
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
	Zoom += (Wide - Zoom) * float(Ease(3.5, Dt));
	Punch *= 1 - float(Ease(6, Dt));
	// Never half in and half out: the waterline would cut the picture
	// Nor with rock between you and her: come in at once, back off slowly
	double Open = 1;
	if (Mode == EMode::Swim) for (int32 I = 3; I <= 10; I++)
	{
		FVector Q = FMath::Lerp(Lead.P, Eye, I * 0.1);
		if (Land.Clear(Q, 0.5).IsNearlyZero()) continue;
		Open = FMath::Max((I - 1) * 0.1, 0.3);
		break;
	}
	Leash = bCut ? Open : Leash + (Open - Leash) * Ease(Open < Leash ? 24 : 2.2, Dt);
	FVector Out = FMath::Lerp(Lead.P, Eye, Leash);
	Land.Clear(Out, 0.7);
	Out.Z = FMath::Max(Out.Z, Land.At(FVector2D(Out)) + 0.8);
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
	ViewAt = Out;
	View = Face;
	Camera->SetFieldOfView(FMath::Clamp(Zoom + Punch * (FWire::Get(EIn::Calm) > 0.5f ? 0.2f : 1.f), 30.f, 118.f));
	{
		// Slow time is a different film: less colour, more edge
		const float Slowed = FMath::Clamp((1 - Pace) * 1.35f, 0.f, 1.f), Dark = FMath::Lerp(Moods[Was].Night, Moods[Mood].Night, Blend);
		FPostProcessSettings& Film = Camera->PostProcessSettings;
		Film.bOverride_ColorSaturation = Film.bOverride_ColorContrast = Film.bOverride_VignetteIntensity = true;
		Film.ColorSaturation = FVector4(1, 1, 1, 1.f - 0.42f * Slowed);
		Film.ColorContrast = FVector4(1, 1, 1, 1.f + 0.12f * Slowed * (1 - Dark));
		Film.VignetteIntensity = 0.22f + 0.5f * Slowed * (1 - Dark * 0.8f);
	}
	Eye.Z = FMath::Max(Eye.Z, Out.Z - 1.0);
	Aim.Z = Aim.Z;

	// What moves with the eye. The dome is as far as the sea is wide.
	const FVector Snap(FMath::GridSnap(Out.X, 0.5) * 100, FMath::GridSnap(Out.Y, 0.5) * 100, 0);
	for (UStaticMeshComponent* C : Around) C->SetWorldLocation(Snap);
	// The bed moves in steps as big as its biggest squares, so every corner is always on the same spot of ground
	Seabed->SetWorldLocation(FVector(FMath::GridSnap(Out.X, 8.0), FMath::GridSnap(Out.Y, 8.0), 0) * 100);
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
		static const FName Names[] = { "P0", "P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8", "P9", "P10", "P11", "P12", "P13", "P14", "P15", "P16", "P17", "P18", "P19" };
		for (int32 I = 0; I < 9; I++) P->SetVectorParameterValue(Names[I], Values[I]);
		for (int32 I = 0; I < 8; I++) P->SetVectorParameterValue(Names[9 + I], FLinearColor(float(Ripple8[I].X), float(Ripple8[I].Y), float(Ripple8[I].Z), float(Ripple8[I].W)));
		P->SetVectorParameterValue(Names[17], FLinearColor(float(Out.X), float(Out.Y), float(Out.Z), Num(A.Rays, B.Rays)));
		P->SetVectorParameterValue(Names[18], FLinearColor(Pace, Rush, Synth->Danger, float(Line)));
		const FVector Going = V * FMath::Max(Pace, 0.1f) * (Mode == EMode::Swim && !bAir ? 1.0 : 0.0);
		P->SetVectorParameterValue(Names[19], FLinearColor(float(Going.X), float(Going.Y), float(Going.Z), 0));
		Sun->SetWorldRotation((-S).Rotation());
		const float Most = FMath::Max3(Light.R, Light.G, Light.B);
		Sun->SetLightColor(Light / Most);
		Sun->SetIntensity(Most);
	}
}

/** What stands on the bottom, as far off as it can be seen. One kind a frame, and only once the eye has moved. */
void APelagicShow::Scenery()
{
	const int32 K = NextSet++ % PropCount;
	if (FVector::DistSquared(ViewAt, SetFrom[K]) < 81) return;
	SetFrom[K] = ViewAt;
	const EProp Kind = EProp(K);
	const bool bTall = Kind == EProp::Rock || Kind == EProp::Arch || Kind == EProp::Column || Kind == EProp::Hull || Kind == EProp::Mast;
	const double Reach = (bTall ? 200 : 112) * (FWire::Get(EIn::Quality) < 0.5f ? 0.65 : 1.0);
	TArray<FTransform> Where;
	TArray<float> Data;
	for (const FProp& P : Land.Props[K])
	{
		if (FVector::DistSquared2D(P.Where.GetLocation(), ViewAt * 100) > FMath::Square(Reach * 100)) continue;
		Where.Add(P.Where);
		Data.Append({ float(K), P.Tint });
	}
	UInstancedStaticMeshComponent* C = Set[K];
	C->ClearInstances();
	if (!Where.Num()) return;
	C->AddInstances(Where, false);
	C->SetCustomData(0, Where.Num() - 1, Data, true);
}

/** Rings, then what the page wants to know */
void APelagicShow::Paint(float Dt)
{
	constexpr int32 Most = 56;
	TArray<FTransform, TInlineAllocator<Most>> Where;
	TArray<float, TInlineAllocator<Most * 3>> Data;
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	int32 Waiting = 0;
	if (Mode != EMode::Look && Mode != EMode::Idle) for (const FRing& R : Course)
	{
		if (Where.Num() >= 32 || (R.bDone && (R.Taken < 0 || Now - R.Taken > 0.6))) continue;
		if (bRun && FVector::DistSquared2D(R.P, Lead.P) > 200 * 200) continue;
		const float State = R.bDone ? 2.f : bRun ? 0.35f : FMath::Min(Waiting++, 1);
		const float Size = R.Size * (R.bDone ? 1 + float(Now - R.Taken) * 1.9f : State == 0 ? 1 + Pulse * 0.05f : 0.94f);
		Where.Add(FTransform(FQuat(FRotationMatrix::MakeFromX(R.Face)), R.P * 100, FVector(Size)));
		Data.Append({ R.Hue, State, float(R.Taken) });
	}
	// Where to strike, on each of them, turned to face whoever is looking
	for (int32 I = 0; I < Orcas.Num(); I++) for (int32 K = 0; K < SpotsOn(Orcas[I]) && Where.Num() < 46; K++)
	{
		const FWhale& W = Orcas[I];
		if (W.Struck >> K & 1 || W.Doing == EDoing::Leave || W.Doing == EDoing::Come) continue;
		const FVector At = SpotAt(W, K), To = (ViewAt - At).GetSafeNormal();
		const bool bThis = Lock == FLock { 1, I, K };
		const float Size = (bThis ? 0.62f : 0.40f) * (W.bOld ? 1.2f : 1.f) * (1 + Pulse * 0.25f);
		Where.Add(FTransform(FQuat(FRotationMatrix::MakeFromX(To)), (At + To * 0.7) * 100, FVector(1, 1, 1) * Size));
		Data.Append({ bThis ? 0.12f : 0.02f, 0.f, -9.f });
	}
	// Two rings turning inside each other, with the pearl between them
	if (bRun) for (int32 I = 0; I < PlaceCount; I++)
	{
		if (Pearls >> I & 1 || Where.Num() > Most - 10 || FVector::DistSquared(Land.Pearls[I], ViewAt) > 85 * 85) continue;
		for (int32 K = 0; K < 3; K++)
		{
			const FQuat Q = FQuat(FVector::UpVector, Now * (1.1 + K * 0.5) + K * 2) * FQuat(FVector::ForwardVector, Now * (0.8 - K * 0.7) + K);
			Where.Add(FTransform(Q, Land.Pearls[I] * 100, FVector(0.60 - K * 0.17) * (1 + Pulse * 0.12f)));
			Data.Append({ K == 2 ? 0.02f : 0.13f, 0.f, -9.f });
		}
	}
	for (const FPing& G : Pings)
	{
		const float Age = float(Now - G.At);
		if (Age > 0.6f || Age < 0 || Where.Num() >= Most) continue;
		Where.Add(FTransform(FQuat(FRotationMatrix::MakeFromX((ViewAt - G.P).GetSafeNormal())), G.P * 100, FVector(G.Size * (0.25f + 2.2f * (1 - FMath::Exp(-Age * 7))))));
		Data.Append({ G.Hue, 2.f, float(G.At) });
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
	// Where things are on the screen, for the page to draw round. Half its width is 1.
	const double Half = FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView * 0.5));
	auto On = [&](const FVector& P, EOut X)
	{
		const FVector L = View.UnrotateVector(P - ViewAt);
		const bool bFront = L.X > 0.1;
		const double F = FMath::Max(FMath::Abs(L.X), 0.1) * Half;
		FWire::Set(X, float(FMath::Clamp(L.Y / F * (bFront ? 1 : 50), -50.0, 50.0)));
		FWire::Set(X, float(FMath::Clamp(-L.Z / F, -50.0, 50.0)), 1);
	};
	FVector Held = Lead.P;
	if (Lock.Kind == 1 && Orcas.IsValidIndex(Lock.At)) Held = SpotAt(Orcas[Lock.At], Lock.Spot);
	else if (Lock.Kind == 2) Held = Fish[Lock.At].P;
	else if (Lock.Kind == 3) Held = Land.Pearls[Lock.At];
	On(Held, EOut::LockX);
	FWire::Set(EOut::Lock, Lock.Kind == 1 ? 10.f : Lock.Kind == 2 ? 1.f + Shoals[Fish[Lock.At].School].Kind : Lock.Kind == 3 ? 5.f : 0.f);
	FWire::Set(EOut::LockFar, float(FVector::Dist(Held, Lead.P)));
	int32 Go = -1, Foes = 0;
	double Least = 1e9;
	for (int32 I = 0; I < PlaceCount; I++)
	{
		const double D = FVector2D::Distance(FVector2D(Lead.P), FVector2D(Places[I].X, Places[I].Y));
		if (!(Found >> I & 1) && D < Least) { Least = D; Go = I; }
	}
	if (Go >= 0) On(FVector(Places[Go].X, Places[Go].Y, -4), EOut::GoX);
	// Been everywhere: then the nearest pearl
	else for (int32 I = 0; I < PlaceCount; I++)
	{
		const double D = FVector::Dist2D(Lead.P, Land.Pearls[I]);
		if (Pearls >> I & 1 || D > Least) continue;
		Least = D;
		Go = PlaceCount + I;
		On(Land.Pearls[I], EOut::GoX);
	}
	FWire::Set(EOut::GoFar, float(Least));
	FWire::Set(EOut::Go, float(Go));
	for (const FWhale& W : Orcas) Foes += W.Doing != EDoing::Leave;
	FWire::Set(EOut::Foes, float(Foes));
	FWire::Set(EOut::Rush, Rush);
	FWire::Set(EOut::Health, float(Health));
	FWire::Set(EOut::ChainLeft, ChainLeft);
	FWire::Set(EOut::Pace, Pace);
	FWire::Set(EOut::Rest, Rest);
	FWire::Set(EOut::Cine, bRun && Awake < CineUntil ? 1.f : 0.f);
	FWire::Set(EOut::Eaten, float(Eaten));
	FWire::Set(EOut::Beaten, float(Beaten));
	FWire::Set(EOut::Found, float(Found));
	FWire::Set(EOut::Pearls, float(Pearls));
	if (bRun)
	{
		int32 Heard = 0;
		const FVector Ahead = Way(FMath::DegreesToRadians(View.Yaw), 0), Across(-Ahead.Y, Ahead.X, 0);
		auto Hear = [&](const FVector& P, EBlip What)
		{
			if (Heard >= 28) return;
			const FVector To = P - Lead.P;
			FWire::Set(EOut::Blip, float(To | Across), Heard * 3);
			FWire::Set(EOut::Blip, float(To | Ahead), Heard * 3 + 1);
			FWire::Set(EOut::Blip, float(What), Heard++ * 3 + 2);
		};
		for (const FWhale& W : Orcas) if (W.Doing != EDoing::Leave) Hear(W.B.P, EBlip::Foe);
		for (int32 I = 0; I < PlaceCount; I++) if (!(Pearls >> I & 1) && FVector::DistSquared(Land.Pearls[I], Lead.P) < 70 * 70) Hear(Land.Pearls[I], EBlip::Pearl);
		for (int32 I = 0; I < PlaceCount; I++) Hear(FVector(Places[I].X, Places[I].Y, 0), Found >> I & 1 ? EBlip::Place : EBlip::New);
		for (const FSchool& S : Shoals) if (S.bNear) Hear(S.Mid, EBlip::Fish);
		for (const FRing& R : Course) if (!R.bDone && FVector::DistSquared2D(R.P, Lead.P) < 130 * 130) Hear(R.P, EBlip::Ring);
		while (Heard < 28) FWire::Set(EOut::Blip, 0, Heard++ * 3 + 2);
	}
	FWire::Set(EOut::Ready, 1);
}

/** How fast the sea runs, against the clock on the wall */
void APelagicShow::Clocks(float Real)
{
	Awake += Real;
	const bool bAsked = Playing() && FWire::Get(EIn::Slow) > 0.5f && Rush > 0 && !bSpent;
	if (FWire::Get(EIn::Slow) < 0.5f) bSpent = false;
	if (bAsked)
	{
		Rush = FMath::Max(Rush - Real * 0.16f, 0.f);
		// Empty: let go before asking again
		if (Rush <= 0) bSpent = true;
	}
	if (bAsked != bSlowed) Synth->Play(bAsked ? EPelagicSound::Slow : EPelagicSound::Quick);
	bSlowed = bAsked;
	float Want = bAsked ? 0.26f : 1.f;
	if (Free > 0) { Free -= Real; Want = FMath::Min(Want, 0.30f); }
	if (bRun && Awake < CineUntil) Want = 0.15f;
	if (!bRun) Want = 1;
	Pace += (Want - Pace) * float(Ease(Want < Pace ? 15 : 5, Real));
	Stop = FMath::Max(Stop - Real, 0.f);
	Rest = FMath::Max(Rest - Real / 9, 0.f);
	Synth->Tape = FMath::Lerp(0.42f, 1.f, FMath::Clamp((Pace - 0.15f) / 0.85f, 0.f, 1.f));
}

void APelagicShow::Tick(float Real)
{
	Super::Tick(Real);
	const EMode Mode = EMode(int32(FWire::Get(EIn::Mode)));
	// Eyes keep to the clock on the wall. Everything they look at keeps to the sea's.
	const float Eyes = Mode == EMode::Hold ? 0.f : FMath::Min(Real, 0.05f);
	if (Eyes > 0) Clocks(Eyes);
	const float Dt = Stop > 0 ? Eyes * 0.02f : Eyes * Pace;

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
		Beat += Eyes * Synth->Tape * UPelagicSynth::Bpm / 60;
		const double Band = Synth->Beats;
		if (Band > 0)
		{
			const double Off = FMath::Frac(Band - Beat + 0.5) - 0.5;
			Beat += Off * Ease(FMath::Abs(Off) > 0.2 ? 8 : 2.5, Eyes);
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
		if (const int32 Hour = FMath::Clamp(FMath::FloorToInt32((RunSeconds - Left) / DaySeconds), 0, MoodCount - 1); bRun && Hour != Mood)
		{
			Was = Mood;
			Mood = Hour;
			Blend = 0;
			MoodAt = Beat;
			FWire::Tell(ENews::Mood, float(Mood));
		}
		if (Beat - MoodAt >= PartBeats && Mode != EMode::Look && !bRun)
		{
			Was = Mood;
			Mood = (Mood + 1) % MoodCount;
			Blend = 0;
			MoodAt += PartBeats;
			if (Beat - MoodAt > PartBeats) MoodAt = Beat;
			FWire::Tell(ENews::Mood, float(Mood));
		}
		Blend = FMath::Min(Blend + Dt / (bRun ? 14.f : 4.2f), 1.f);
		const float Hot = bRun ? 0.30f + FMath::Min(Chain, 20) * 0.026f + (Orcas.Num() ? 0.3f : 0.f) : 0.32f + 0.6f * FMath::Clamp(float((Beat - MoodAt) / 24), 0.f, 1.f);
		Energy += ((Mode == EMode::Look ? 0.25f : Hot) - Energy) * float(Ease(1.2, Dt));
		Synth->Energy = Energy;
		Synth->Mood = Mood;

		// Small steps, so a slow frame swims the same line as a fast one
		for (float Todo = Dt; Todo > 0.0001f; Todo -= 1.f / 120)
		{
			const float Step = FMath::Min(Todo, 1.f / 120);
			const FVector From = Lead.P;
			if (bAir) Fly(Step);
			else Swim(Step);
			if (Mode != EMode::Look) TakeRings(From);
			if (!bRun && Mode == EMode::Swim) break;
			else Pitch += (FMath::Clamp((-3.2 - Lead.P.Z) * 0.2, -0.4, 0.4) - Pitch) * Ease(3, Step);
		}
		for (PathTime += Dt; PathTime >= 1.0 / 60; PathTime -= 1.0 / 60) { Path[++PathAt & (Trail - 1)] = Lead; PathV[PathAt & (Trail - 1)] = V; }
		Schools(Dt);
		if (Mode != EMode::Look) Herd(Dt);
		if (bRun) Arrive();
		Whales(Dt);
		Aimed();
		if (bRun) Explore();
		if (const float C = FWire::Get(EIn::Calls); C != Calls) { Calls = C; if (Playing()) Call(); }
		if (ChainLeft > 0 && (ChainLeft -= Dt / 8) <= 0) { ChainLeft = 0; Chain = 0; }
		int32 Near = 0;
		for (const FWhale& W : Orcas) Near += W.Doing != EDoing::Leave;
		Synth->Danger = Near ? 1.f : 0.f;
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
				FWire::Tell(ENews::Over, Wave >= 4 && !Near ? 1 : 0);
				Synth->Play(EPelagicSound::Win);
			}
		}
	}
	Look(Eyes);
	Scenery();
	Follow();
	Paint(Dt);
}
