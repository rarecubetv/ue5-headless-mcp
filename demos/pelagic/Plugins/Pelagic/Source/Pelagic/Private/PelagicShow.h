// The whole game: the sea, the herd, what they hunt, what hunts them, and the camera.
// PelagicShow.cpp has the swimming, the camera and the frame. PelagicHunt.cpp has everything else that is alive.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "PelagicLand.h"
#include "PelagicMoods.h"
#include "PelagicSynth.h"
#include "PelagicWire.h"
#include "PelagicShow.generated.h"

class UCameraComponent;
class UDirectionalLightComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UStaticMeshComponent;
class UTexture2D;
namespace Pelagic { struct FShape; }
using Pelagic::EIn;
using Pelagic::EMode;
using Pelagic::EProp;
using Pelagic::FLand;
using Pelagic::FWire;
using Pelagic::MoodCount;
using Pelagic::PropCount;

UCLASS()
class APelagicGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	APelagicGameMode();
	virtual void StartPlay() override;
};

/** Everything here is in metres and seconds. It turns into centimetres on the way to the engine. */
UCLASS()
class APelagicShow : public AActor
{
	GENERATED_BODY()

public:
	APelagicShow();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

private:
	/** Where a dolphin is and what its body is doing */
	struct FBody
	{
		FVector P = FVector::ZeroVector;
		FQuat Q = FQuat::Identity;
		float Phase = 0, Beat = 0.3f, Turn = 0, Dive = 0;
	};
	struct FRing
	{
		FVector P, Face;
		float Size = 2.3f, Hue = 0;
		double Taken = -1;
		bool bAir = false, bDone = false;
	};
	/** One of the herd: it keeps a place by the lead, but it swims for itself */
	struct FMate
	{
		FBody B;
		FVector V = FVector::ZeroVector;
		float Roll = 0, Wait = 0;
		bool bAir = false, bIn = false;
		/** 0: following. 1: after a whale. 2: after a fish. */
		int32 After = 0, At = 0;
	};
	struct FFish
	{
		FVector P, Seat, V = FVector::ZeroVector;
		float Yaw = 0, Pitch = 0, Phase = 0, Size = 0, Seed = 0;
		/** When there is one here again */
		double Back = 0;
		int32 School = 0;
	};
	struct FSchool
	{
		FVector Home, Mid, Go = FVector::ZeroVector;
		float Range = 20, Turn = 0;
		int32 Kind = 0, First = 0, Num = 0;
		bool bNear = false;
	};
	enum class EDoing : uint8 { Come, Circle, Wind, Charge, Past, Reel, Leave };
	struct FWhale
	{
		FBody B;
		double Yaw = 0, Pitch = 0;
		EDoing Doing = EDoing::Come;
		float For = 0, Side = 1, Speed = 14, Flash = 0, Roll = 0;
		uint8 Struck = 0;
		bool bOld = false;
	};
	/** What is lined up, or being gone after. Same kinds as FMate, and 3 is a pearl. */
	struct FLock
	{
		int32 Kind = 0, At = 0, Spot = 0;
		bool operator==(const FLock& B) const { return Kind == B.Kind && At == B.At && Spot == B.Spot; }
	};
	/** A ring of light that opens and is gone: a bite, a blow */
	struct FPing { FVector P; double At = -9; float Size = 1, Hue = 0; };

	UStaticMeshComponent* Still(const Pelagic::FShape& Shape, const TCHAR* Material, float Reach);
	UInstancedStaticMeshComponent* Many(const Pelagic::FShape& Shape, const TCHAR* Material, int32 Floats, float Reach);
	UMaterialInstanceDynamic* Dress(const TCHAR* Material);

	double Sea(const FVector& P) const;
	void Restart(bool bRun);
	void Swim(float Dt);
	void Fly(float Dt);
	void Steer(float Dt, float& X, float& Y, bool& bKick);
	void LayRings();
	void LayTrail();
	void TakeRings(const FVector& From);
	const FRing* NextRing() const;
	void Follow();
	void Look(float Dt);
	void Scenery();
	void Clocks(float Real);
	void Explore();

	void Stock();
	void Schools(float Dt);
	void Herd(float Dt);
	void Whales(float Dt);
	void Arrive();
	void Aimed();
	void DashAt(float Dt);
	void Call();
	void Bite(int32 I, bool bLead);
	void Strike(int32 I, int32 Spot, bool bLead);
	void Hurt(FWhale& W);
	int32 SpotsOn(const FWhale& W) const { return W.bOld ? 5 : 3; }
	FVector SpotAt(const FWhale& W, int32 Spot) const;
	/** Something worth points: it keeps the chain alive and fills the rush */
	void Act(float Points, float Gain);
	void Ping(const FVector& At, float Size, float HueOf);
	bool Playing() const { return bRun && EMode(int32(FWire::Get(EIn::Mode))) == EMode::Swim; }
	void Paint(float Dt);
	void Splash(const FVector& At, const FVector& Going, float Size);
	/** Kind: 2 is any colour, 2 and a bit is that hue, 3 is silver */
	void Sparks(const FVector& At, const FVector& Going, int32 Count, float Speed, float Kind = 2);
	void Bubbles(const FVector& At, const FVector& Going, int32 Count);
	void Drop(const FVector& From, const FVector& Speed, float Size, float Kind);
	void Ripple(const FVector& At, float Size);
	int32 Times() const { return 1 + FMath::Min(Chain / 4, 9); }

	/** How long each part of the show lasts, in beats, and each part of a day when somebody is playing */
	static constexpr double PartBeats = 48, DayBeats = 168, DaySeconds = DayBeats * 60 / UPelagicSynth::Bpm, RunSeconds = DaySeconds * MoodCount;

	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY() TObjectPtr<UPelagicSynth> Synth;
	UPROPERTY() TObjectPtr<UMaterialParameterCollection> Palette;
	UPROPERTY() TObjectPtr<UTexture2D> Ripples;
	UPROPERTY() TObjectPtr<UTexture2D> Shore;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Around;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Dome;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Seabed;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Pod;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Horizon;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rings;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drops;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Hunting;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Shoal;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Strewn;
	/** One for each kind of thing that stands on the bottom */
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Set;

	TArray<uint8> Soft;
	FRandomStream Dice { 59 };
	FLand Land;
	FVector SetFrom[PropCount];
	int32 NextSet = 0;

	// Time and music
	double Now = 0, Beat = 0, Left = 0, MoodAt = 0;
	int32 Mood = 0, Was = 4, Picked = 0;
	float Blend = 1, Energy = 0.3f, Pulse = 0;
	bool bRun = false;

	// Slow time. Awake is the clock on the wall: it runs on while the sea holds still.
	double Awake = 0, CineUntil = -1;
	float Pace = 1, Stop = 0, Free = 0;
	bool bSlowed = false, bSpent = false, bWasCine = false;
	FVector CineAt = FVector::ZeroVector;
	double CineTurn = 0;
	int32 CineWho = 0;
	/** How much of the way back from her the camera has to itself */
	double Leash = 1;

	// The lead
	FBody Lead;
	FVector V = FVector(9, 0, 0);
	double Yaw = 0, Pitch = 0;
	float Speed = 9.5f, Flip = 0, Spin = 0, Bank = 0, Apex = 0, Kicked = 9, Stun = 0;
	bool bAir = false;
	float WantX = 0, WantY = 0, Twirl = 0, Stretch = 0;
	float Kicks = 0, Calls = 0, Runs = 0, Reveals = 0, Sounds = 0;
	double RevealAt = -9;
	float RevealWas = 0;

	// The course
	TArray<FRing> Course;
	FVector Pen = FVector::ZeroVector;
	double PenYaw = 0;
	int32 Phrase = 0, Hue = 0, Leg = 0;

	// The score
	double Score = 0, SafeUntil = 0, EdgeAt = -99;
	int32 Chain = 0, Best = 0, Taken = 0, PodSize = 3, Eaten = 0, Beaten = 0, Fed = 0, Health = 5, Found = 0, Pearls = 0, Here = -1;
	float ChainLeft = 0, Rush = 0.5f, Rest = 0;

	// What there is to hunt, and what hunts
	TArray<FFish> Fish;
	TArray<FSchool> Shoals;
	TArray<FWhale> Orcas;
	FLock Lock, Dash;
	float DashFor = 0, Locked = 0, FoesFor = 0;
	int32 Wave = 0;
	bool bStruck = false;
	FPing Pings[12];
	int32 NextPing = 0;

	// The herd goes where the lead was
	static constexpr int32 Trail = 512, MostPod = 12;
	FBody Path[Trail];
	FVector PathV[Trail] = {};
	FMate Mates[MostPod];
	int64 PathAt = 0;
	double PathTime = 0;

	// The camera
	FVector Eye = FVector(-8, 0, -2), Aim = FVector::ZeroVector;
	float Zoom = 78, Shake = 0, Lean = 0, Beside = 0, Punch = 0;
	FVector ViewAt = FVector::ZeroVector;
	FRotator View = FRotator::ZeroRotator;
	int32 Shot = 0;
	/** The highest of the pod, and the middle of it */
	double High = 0;
	FVector Middle = FVector::ZeroVector;
	bool bPosing = false, bSnap = false;
	double ShotUntil = 0, Landed = 0;

	static constexpr int32 MostDrops = 2200;
	int32 NextDrop = 0, NextRipple = 0;
	FVector4 Ripple8[8];

	// How the frame rate is doing
	float Slow = 0, Fps = 60, Scale = 100, ScaleHold = 4, Fits = 100, Easy = 0, Raised = 99;
};
